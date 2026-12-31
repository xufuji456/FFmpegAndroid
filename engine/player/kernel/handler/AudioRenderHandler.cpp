
/**
 * Note: Handler of Audio Render
 * Date: 2026/6/6
 * Author: frank
 */

#include "AudioRenderHandler.h"

#include "common/NextConfig.h"
#include "NextLog.h"
#include "NextMessage.h"

#define TAG "AuRenderHandler"

AudioRenderHandler::AudioRenderHandler(sp<AudioDecodeHandler> &audioDecodeHandler,
                                       const sp<PlayerLink> &pLink,
                                       NotifyCallback notifyCb,
                                       const char *threadName)
        : BaseThread(threadName),
          mPlayerLink(pLink),
          mAudioDecodeHandler(audioDecodeHandler),
          mNotifyCb(std::move(notifyCb)) {
    mFrameBuffer = std::make_unique<FrameBuffer>();
}

AudioRenderHandler::~AudioRenderHandler() {
    release();
    mAudioRender.reset();
    if (mAudioCallback) {
        mAudioCallback.reset();
    }
    if (mFrameBuffer) {
        mFrameBuffer->release();
    }
    swr_free(&mSwrContext);
    av_freep(&mAudioNewBuf);
    av_freep(&mAudioBuf1);
    mAudioBuf1Size = 0;
    mAudioDecodeHandler.reset();
    mMediaInfo.reset();
}

void AudioRenderHandler::setConfig(const sp<GeneralConfig> &config) {
    std::unique_lock<std::mutex> lock(mLock);
    mGeneralConfig = config;
}

int AudioRenderHandler::prepare(sp<MediaInfo> &mediaInfo) {
    int ret = RESULT_OK;
    mMediaInfo = mediaInfo;
    mAudioRender = AudioRenderFactory::createAudioRender();

    ret = init();
    if (ret != RESULT_OK) {
        notifyListener(MSG_ON_ERROR, ERROR_RENDER_AUDIO_INIT);
        return ret;
    }
    return ret;
}

int AudioRenderHandler::init() {
    if (!mAudioRender) {
        NEXT_LOGE(TAG, "init failed, audio render is null\n");
        return ERROR_PLAYER_NOT_INIT;
    }
    if (bPaused) {
        mAudioRender->pauseAudio(true);
    }

    int streamIndex = mMediaInfo->audio_index;

    for (auto & it : mMediaInfo->track_info) {
        if (it.stream_type == AVMEDIA_TYPE_AUDIO && it.stream_index == streamIndex) {
            mBytesPerSec = av_samples_get_buffer_size(nullptr, it.channels, it.sample_rate,
                                                      AVSampleFormat(it.sample_fmt), 1);
            // set audio parameters
            mDesired.channels       = it.channels;
            mDesired.sample_rate    = it.sample_rate;
            av_channel_layout_uninit(&mDesiredLayout);
            av_channel_layout_default(&mDesiredLayout, it.channels);
            mDesired.channel_layout = &mDesiredLayout;

            mDesired.silence = 0;
            mDesired.format  = (AVSampleFormat) it.sample_fmt;
            mDesired.samples =
                    std::max(kAudioMinBufferSize,
                             2 << av_log2(mDesired.sample_rate /
                                                  mAudioRender->getAudioCallBack()));
            NEXT_LOGI(TAG,
                      "openAudio wanted channels:%d, sampleRate:%d, format:%s\n",
                      mDesired.channels, mDesired.sample_rate,
                      av_get_sample_fmt_name(static_cast<AVSampleFormat>(mDesired.format)));
            break;
        }
    }

    mAudioCallback = std::make_unique<AudioCallbackClass>(
            reinterpret_cast<void *>(this), audioDataCallback);
    int ret = mAudioRender->openAudio(mDesired, mObtained, mAudioCallback);
    if (ret < 0) {
        notifyListener(MSG_ON_ERROR, ERROR_RENDER_AUDIO_INIT, static_cast<int32_t>(ret));
        NEXT_LOGE(TAG, "openAudio error:%d", ret);
        return ERROR_RENDER_AUDIO_INIT;
    }

    av_channel_layout_uninit(&mObtainedLayout);
    av_channel_layout_default(&mObtainedLayout, mObtained.channels);
    mObtained.channel_layout = &mObtainedLayout;
    mBytesPerSec = av_samples_get_buffer_size(nullptr, mObtained.channels, mObtained.sample_rate,
                                              (AVSampleFormat) mObtained.format, 1);
    mAudioRender->setDefaultDelay(
            (static_cast<double>(2 * mObtained.size)) / mBytesPerSec);
    mAudioDelay = mAudioRender->getDelay();
    mCurrentInfo = mObtained;

    char buf[256] = {0};
    av_channel_layout_describe(mObtained.channel_layout, buf, sizeof(buf));
    NEXT_LOGD(TAG,"AudioRender init channels:%d, sampleRate:%d, "
            "channelLayout:%s, format:%s\n",
            mObtained.channels, mObtained.sample_rate, buf,
            av_get_sample_fmt_name(static_cast<AVSampleFormat>(mObtained.format)));

    return RESULT_OK;
}

void AudioRenderHandler::executeTask() {

}

int AudioRenderHandler::startRender() {
    std::unique_lock<std::mutex> lock(mLock);
    bPaused = false;
    mPlayerLink->audio_clock->setClock(mPlayerLink->audio_clock->getClock());
    mPlayerLink->audio_clock->setPause(false);
    if (mAudioRender) {
        mAudioRender->pauseAudio(false);
    }
    return RESULT_OK;
}

int AudioRenderHandler::pauseRender() {
    std::unique_lock<std::mutex> lock(mLock);
    bPaused = true;
    if (mAudioRender) {
        mAudioRender->pauseAudio(true);
    }
    mPlayerLink->audio_clock->setPause(true);
    return RESULT_OK;
}

int AudioRenderHandler::resampleAudioData(std::unique_ptr<FrameBuffer> &buffer) {
    int dataSize = 0;
    int resampledSize = 0;
    int wanted_nb_samples;

    if (!buffer->channel[0]) {
        NEXT_LOGE(TAG, "Invalid audio data\n");
        return ERROR_PLAYER_TRY_AGAIN;
    }
    dataSize =
            av_samples_get_buffer_size(nullptr, buffer->numChannels, buffer->sampleSize,
                                       AVSampleFormat(buffer->format), 1);

    wanted_nb_samples = buffer->sampleSize;
    if ((AVSampleFormat) buffer->format != mCurrentInfo.format ||
        buffer->numChannels != mCurrentInfo.channels ||
//        av_channel_layout_compare(buffer->channelLayout, mCurrentInfo.channel_layout) || // todo
        buffer->sampleRate != mCurrentInfo.sample_rate ||
        (wanted_nb_samples != buffer->sampleSize && !mSwrContext)) {
        AVDictionary *swr_opts = nullptr;
        swr_free(&mSwrContext);
        int ret = swr_alloc_set_opts2(
                &mSwrContext, mObtained.channel_layout,
                (AVSampleFormat) mObtained.format,
                mObtained.sample_rate, buffer->channelLayout,
                (enum AVSampleFormat) buffer->format, buffer->sampleRate, 0, nullptr);
        if (ret < 0) {
            NEXT_LOGE(TAG,
                      "Cannot create sample rate converter for conversion of %d Hz "
                      "%s %d channels to %d Hz %s %d channels!\n",
                      buffer->sampleRate,
                      av_get_sample_fmt_name((enum AVSampleFormat) buffer->format),
                      buffer->numChannels, mObtained.sample_rate,
                      av_get_sample_fmt_name((AVSampleFormat) mObtained.format),
                      mObtained.channels);
            return ERROR_RENDER_AUDIO_SWR;
        }

        av_opt_set_dict(mSwrContext, &swr_opts);
        av_dict_free(&swr_opts);

        if (swr_init(mSwrContext) < 0) {
            NEXT_LOGE(TAG, "Create converter fail, from %d Hz "
                      "%s %d channels to %d Hz %s %d channels\n",
                      buffer->sampleRate,
                      av_get_sample_fmt_name((enum AVSampleFormat) buffer->format),
                      buffer->numChannels, mObtained.sample_rate,
                      av_get_sample_fmt_name((AVSampleFormat) mObtained.format),
                      mObtained.channels);
            swr_free(&mSwrContext);
            return ERROR_RENDER_AUDIO_SWR;
        }

        NEXT_LOGD(TAG,
                  "Created converter from %d Hz %s %d ch to %d Hz %s %d ch\n",
                  buffer->sampleRate,
                  av_get_sample_fmt_name((enum AVSampleFormat) buffer->format),
                  buffer->numChannels, mObtained.sample_rate,
                  av_get_sample_fmt_name((AVSampleFormat) mObtained.format),
                  mObtained.channels);

//        mCurrentInfo.channel_layout = buffer->channelLayout; // todo
        mCurrentInfo.channels    = buffer->numChannels;
        mCurrentInfo.sample_rate = buffer->sampleRate;
        mCurrentInfo.format      = (AVSampleFormat) buffer->format;
    }
    if (mSwrContext) {
        const auto **in = (const uint8_t **) &buffer->channel;
        uint8_t **out   = &mAudioBuf1;
        int out_count   = static_cast<int>(static_cast<int64_t>(wanted_nb_samples) *
                mObtained.sample_rate / buffer->sampleRate + 256);
        int out_size = av_samples_get_buffer_size(
                nullptr, mObtained.channels, out_count,
                (AVSampleFormat) mObtained.format, 0);
        int len2;
        if (out_size < 0) {
            NEXT_LOGE(TAG, "av_samples_get_buffer_size() failed\n");
            return ERROR_RENDER_AUDIO_SWR;
        }
        if (wanted_nb_samples != buffer->sampleSize) {
            if (swr_set_compensation(mSwrContext,
                                     (wanted_nb_samples - buffer->sampleSize) *
                                     mObtained.sample_rate / buffer->sampleRate,
                                     wanted_nb_samples * mObtained.sample_rate /
                                     buffer->sampleRate) < 0) {
                NEXT_LOGE(TAG, "swr_set_compensation() failed\n");
                return ERROR_RENDER_AUDIO_SWR;
            }
        }
        av_fast_malloc(&mAudioBuf1, &mAudioBuf1Size, out_size);

        if (!mAudioBuf1) {
            NEXT_LOGE(TAG, "malloc mAudioBuf1 failed\n");
            return ERROR_RENDER_AUDIO_SWR;
        }

        len2 = swr_convert(mSwrContext, out, out_count, in, buffer->sampleSize);
        if (len2 < 0) {
            NEXT_LOGE(TAG, "swr_convert failed, ret=%s\n", av_err2str(len2));
            return ERROR_RENDER_AUDIO_SWR;
        }
        if (len2 == out_count) {
            NEXT_LOGW(TAG, "audio buffer is probably too small\n");
            if (swr_init(mSwrContext) < 0)
                swr_free(&mSwrContext);
        }
        mAudioBuf = mAudioBuf1;
        int bytes_per_sample = av_get_bytes_per_sample((AVSampleFormat) mObtained.format);
        resampledSize = len2 * mObtained.channels * bytes_per_sample;
        mBytesPerSec =
                mObtained.sample_rate * mObtained.channels * bytes_per_sample;
    } else {
        mAudioBuf = buffer->channel[0];
        resampledSize = dataSize;
    }
    if (!bFirstFrameDecoded) {
        bFirstFrameDecoded = true;
        notifyListener(MSG_AUDIO_DECODE_START);
    }
    return resampledSize;
}

void AudioRenderHandler::getAudioData(char *data, int &len) {
    if (!data || len <= 0) {
        return;
    }
    std::unique_lock<std::mutex> lock(mLock);
    int left_size = len;
    int offset = 0;
    double current_pts = 0;
    memset(data, 0, len);

    if (bAbort) {
        return;
    }

    if (mAudioRender && mPlaybackRate > 0.0f) {
        mAudioRender->setPlaybackRate(mPlaybackRate);
        mPlaybackRate = 0.0f;
    }

    if (bVolumeChanged) {
        bVolumeChanged = false;
        if (mAudioRender) {
            NEXT_LOGD(TAG, "volume changed %f %f\n", mLeftVolume, mRightVolume);
            mAudioRender->setPlaybackVolume((mLeftVolume + mRightVolume) / 2);
        }
    }

    while (left_size > 0 && !bAbort) {
        if (mLastReadPos == 0) {
            mFrameBuffer->release();
            mAudioBufSize = 0;

            std::unique_ptr<FrameBuffer> buffer;
            lock.unlock();
            int32_t ret = readFrame(buffer);
            if (ret != RESULT_OK || !buffer) {
                return;
            }

            // resample
            int resampled_data_size = resampleAudioData(buffer);
            if (resampled_data_size <= 0) {
                NEXT_LOGW(TAG, "Failed to resample audio data, ret=%d\n", resampled_data_size);
                return;
            }

            lock.lock();
            mFrameBuffer = std::move(buffer);
            mAudioBufSize = resampled_data_size;
        }

        if (mFrameBuffer->serial != mAudioDecodeHandler->getSerial()) {
            mLastReadPos = 0;
            mAudioBufSize = 0;
            if (mAudioRender) {
                mAudioRender->flushAudio();
            }
            return;
        }

        int write_size = std::min(left_size, mAudioBufSize - mLastReadPos);
        if (mMute.load()) {
            memset(data + offset, 0, write_size);
        } else {
            memcpy(data + offset, mAudioBuf + mLastReadPos, write_size);
        }

        mLastReadPos += write_size;
        offset += write_size;
        left_size -= write_size;

        if (mBytesPerSec > 0) {
            current_pts = static_cast<double>(mFrameBuffer->pts) +
                          static_cast<double>(mLastReadPos) / mBytesPerSec * 1000;
        } else {
            current_pts = static_cast<double>(mFrameBuffer->pts);
        }

        if (mLastReadPos == mAudioBufSize) {
            mLastReadPos = 0;
        }
    }

    lock.unlock();

    if (current_pts > 0) {
        mPlayerLink->audio_clock->setClock(current_pts / 1000.0 - mAudioDelay);
        if (mPlayerLink->audio_clock->getClockSerial() != mFrameBuffer->serial) {
            mPlayerLink->audio_clock->setClockSerial(mFrameBuffer->serial);
        }
    }

    if (!mPlayerLink->first_audio_rendered) {
        mPlayerLink->first_audio_rendered = true;
        notifyListener(MSG_AUDIO_RENDER_START);
    }

    if (mFrameBuffer->serial >= 0 &&
        mPlayerLink->last_audio_seek_serial == mFrameBuffer->serial) {
        int latest_audio_seek_load_serial =
                mPlayerLink->last_audio_seek_serial.exchange(-1, std::memory_order_seq_cst);
        if (latest_audio_seek_load_serial == mFrameBuffer->serial) {
            bool is_master_audio = (getMasterSyncType(mPlayerLink) == CLOCK_AUDIO);
            notifyListener(MSG_AUDIO_SEEK_RENDER_START, is_master_audio ? 1 : 0);
        }
    }
}

void AudioRenderHandler::audioDataCallback(void *opaque, char *data, int &len) {
    auto *thiz = reinterpret_cast<AudioRenderHandler *>(opaque);
    thiz->getAudioData(data, len);
}

int AudioRenderHandler::readFrame(std::unique_ptr<FrameBuffer> &buffer) {
    if (!mAudioDecodeHandler)
        return ERROR_PARSE_NOT_INIT;
    return mAudioDecodeHandler->getFrame(buffer);
}

void AudioRenderHandler::notifyListener(int what, int arg1, int arg2) {
    if (mNotifyCb) {
        mNotifyCb(what, arg1, arg2, nullptr, 0);
    }
}

void AudioRenderHandler::setPlaybackRate(const float rate) {
    if (rate > 0.0f) {
        mPlaybackRate = rate;
    }
}

void AudioRenderHandler::setVolume(const float leftVolume, const float rightVolume) {
    if (std::abs(mLeftVolume - leftVolume) < FLT_EPSILON &&
        std::abs(mRightVolume - rightVolume) < FLT_EPSILON) {
        return;
    }
    mLeftVolume    = std::min(std::max(leftVolume, 0.0f), 1.0f);
    mRightVolume   = std::min(std::max(rightVolume, 0.0f), 1.0f);
    bVolumeChanged = true;
}

void AudioRenderHandler::setMute(bool mute) {
    mMute.store(mute);
}

int AudioRenderHandler::flush() {
    std::unique_lock<std::mutex> lock(mLock);
    mCond.notify_one();
    return RESULT_OK;
}

int AudioRenderHandler::stop() {
    std::unique_lock<std::mutex> lock(mLock);
    bAbort = true;
    mCond.notify_all();
    return RESULT_OK;
}

void AudioRenderHandler::release() {
    if (bReleased.exchange(true)) {
        return;
    }
    NEXT_LOGI(TAG, "release begin\n");
    bAbort = true;
    if (mAudioRender) {
        mAudioRender->closeAudio(true);
    }
    std::lock_guard<std::mutex> lock(mLock);
    mDesired.channel_layout     = nullptr;
    mObtained.channel_layout    = nullptr;
    mCurrentInfo.channel_layout = nullptr;
    av_channel_layout_uninit(&mDesiredLayout);
    av_channel_layout_uninit(&mObtainedLayout);
    NEXT_LOGI(TAG, "release end\n");
}
