/**
 * Note: Handler of subtitle: decode text subtitle, and notify text synced with master clock
 * Date: 2026/12/13
 * Author: frank
 */

#include "SubtitleHandler.h"

#include <cmath>

#include "NextErrorCode.h"
#include "NextLog.h"
#include "NextMessage.h"

#define TAG "SubtitleHandler"

#define SUBTITLE_CHECK_INTERVAL_MS 40
#define SUBTITLE_MAX_CUE_COUNT     2000
#define SUBTITLE_KEEP_PAST_MS      10000

SubtitleHandler::SubtitleHandler(const sp<PlayerLink> &pLink,
                                 NotifyCallback notifyCb, const char *threadName)
        : BaseThread(threadName),
          mPlayerLink(pLink),
          mNotifyCallback(std::move(notifyCb)) {}

SubtitleHandler::~SubtitleHandler() {
    release();
}

int SubtitleHandler::prepare(const sp<MediaInfo> &mediaInfo) {
    if (!mediaInfo) {
        return ERROR_PLAYER_NOT_INIT;
    }
    std::unique_lock<std::mutex> lock(mLock);
    for (auto &track : mediaInfo->track_info) {
        if (track.stream_type != AVMEDIA_TYPE_SUBTITLE) {
            continue;
        }
        const AVCodecDescriptor *desc = avcodec_descriptor_get(static_cast<AVCodecID>(track.codec_id));
        if (!desc || !(desc->props & AV_CODEC_PROP_TEXT_SUB)) {
            NEXT_LOGW(TAG, "unsupported subtitle codec: %d, stream=%d\n",
                      track.codec_id, track.stream_index);
            continue;
        }
        AVRational tb{track.time_base_num, track.time_base_den};
        if (tb.num <= 0 || tb.den <= 0) {
            tb = {1, 1000};
        }
        const AVCodec *codec = avcodec_find_decoder(static_cast<AVCodecID>(track.codec_id));
        if (!codec) {
            if (track.codec_id == AV_CODEC_ID_MOV_TEXT) {
                SubtitleStream &stream = mStreams[track.stream_index];
                stream.builtinSubDecoder = true;
                stream.time_base       = tb;
                NEXT_LOGI(TAG, "open subtitle stream=%d, codec=mov_text(builtin), lang=%s\n",
                          track.stream_index, track.language.c_str());
            } else {
                NEXT_LOGW(TAG, "subtitle decoder not found: %s\n", desc->name);
            }
            continue;
        }
        AVCodecContext *ctx = avcodec_alloc_context3(codec);
        if (!ctx) {
            continue;
        }
        ctx->pkt_timebase = tb;
        if (track.extra_data && track.extra_data_size > 0) {
            ctx->extradata = static_cast<uint8_t *>(
                    av_mallocz(track.extra_data_size + AV_INPUT_BUFFER_PADDING_SIZE));
            if (ctx->extradata) {
                memcpy(ctx->extradata, track.extra_data, track.extra_data_size);
                ctx->extradata_size = track.extra_data_size;
            }
        }
        int ret = avcodec_open2(ctx, codec, nullptr);
        if (ret < 0) {
            NEXT_LOGE(TAG, "open subtitle decoder %s failed: %d\n", codec->name, ret);
            avcodec_free_context(&ctx);
            continue;
        }
        SubtitleStream &stream = mStreams[track.stream_index];
        stream.codec_ctx = ctx;
        stream.time_base = tb;
        NEXT_LOGI(TAG, "open subtitle stream=%d, codec=%s, lang=%s\n",
                  track.stream_index, codec->name, track.language.c_str());
    }
    if (mStreams.empty()) {
        return ERROR_DECODE_SUB_NONE;
    }
    // select the first subtitle track by default
    mSelectedIndex = mStreams.begin()->first;
    lock.unlock();

    this->start();
    return RESULT_OK;
}

void SubtitleHandler::putPacket(const AVPacket *pkt) {
    if (!pkt || bAbort) {
        return;
    }
    std::lock_guard<std::mutex> lock(mLock);
    auto it = mStreams.find(pkt->stream_index);
    if (it == mStreams.end()) {
        return;
    }
    SubtitleStream &stream = it->second;

    if (stream.builtinSubDecoder) {
        if (pkt->pts == AV_NOPTS_VALUE) {
            return;
        }
        SubtitleCue cue;
        cue.start_ms = av_rescale_q(pkt->pts, stream.time_base, {1, 1000});
        cue.end_ms   = pkt->duration > 0
                       ? cue.start_ms + av_rescale_q(pkt->duration, stream.time_base, {1, 1000})
                       : INT64_MAX;
        cue.text     = parseSubtitle(pkt->data, pkt->size);
        addCue(stream, std::move(cue));
        return;
    }

    if (!stream.codec_ctx) {
        return;
    }
    AVSubtitle sub{};
    int gotSub = 0;
    int ret = avcodec_decode_subtitle2(stream.codec_ctx, &sub, &gotSub, const_cast<AVPacket *>(pkt));
    if (ret < 0 || !gotSub) {
        return;
    }

    int64_t ptsMs;
    if (sub.pts != AV_NOPTS_VALUE) {
        ptsMs = av_rescale_q(sub.pts, AV_TIME_BASE_Q, {1, 1000});
    } else if (pkt->pts != AV_NOPTS_VALUE) {
        ptsMs = av_rescale_q(pkt->pts, stream.time_base, {1, 1000});
    } else {
        avsubtitle_free(&sub);
        return;
    }

    SubtitleCue cue;
    cue.start_ms = ptsMs + sub.start_display_time;
    if (sub.end_display_time > sub.start_display_time && sub.end_display_time != UINT32_MAX) {
        cue.end_ms = ptsMs + sub.end_display_time;
    } else if (pkt->duration > 0) {
        cue.end_ms = cue.start_ms + av_rescale_q(pkt->duration, stream.time_base, {1, 1000});
    } else {
        cue.end_ms = INT64_MAX;
    }

    for (unsigned i = 0; i < sub.num_rects; i++) {
        AVSubtitleRect *rect = sub.rects[i];
        if (!rect) {
            continue;
        }
        std::string line;
        if (rect->type == SUBTITLE_ASS && rect->ass) {
            line = assToText(rect->ass);
        } else if (rect->type == SUBTITLE_TEXT && rect->text) {
            line = trim(rect->text);
        }
        if (!line.empty()) {
            if (!cue.text.empty()) {
                cue.text += '\n';
            }
            cue.text += line;
        }
    }
    avsubtitle_free(&sub);

    addCue(stream, std::move(cue));
}

void SubtitleHandler::addCue(SubtitleStream &stream, SubtitleCue &&cue) {
    if (!stream.cues.empty() && stream.cues.back().end_ms == INT64_MAX &&
        stream.cues.back().start_ms <= cue.start_ms) {
        stream.cues.back().end_ms = cue.start_ms;
    }
    if (cue.text.empty()) {
        return;
    }
    if (stream.cues.empty() || stream.cues.back().start_ms <= cue.start_ms) {
        stream.cues.push_back(std::move(cue));
    } else {
        auto pos = stream.cues.begin();
        while (pos != stream.cues.end() && pos->start_ms <= cue.start_ms) {
            ++pos;
        }
        stream.cues.insert(pos, std::move(cue));
    }
    while (stream.cues.size() > SUBTITLE_MAX_CUE_COUNT) {
        stream.cues.pop_front();
    }
}

void SubtitleHandler::flush() {
    std::lock_guard<std::mutex> lock(mLock);
    for (auto &it : mStreams) {
        it.second.cues.clear();
        if (it.second.codec_ctx) {
            avcodec_flush_buffers(it.second.codec_ctx);
        }
    }
    bForceRefresh = true;
    mCond.notify_all();
}

int SubtitleHandler::selectTrack(int streamIndex) {
    std::lock_guard<std::mutex> lock(mLock);
    if (streamIndex >= 0 && mStreams.find(streamIndex) == mStreams.end()) {
        NEXT_LOGE(TAG, "selectTrack: invalid subtitle stream %d\n", streamIndex);
        return ERROR_PARSE_SWITCH_SUB;
    }
    NEXT_LOGI(TAG, "select subtitle stream: %d -> %d\n", mSelectedIndex, streamIndex);
    bForceRefresh  = true;
    mSelectedIndex = streamIndex;
    mCond.notify_all();
    return RESULT_OK;
}

int SubtitleHandler::getSelectedTrack() {
    std::lock_guard<std::mutex> lock(mLock);
    return mSelectedIndex;
}

std::string SubtitleHandler::findSubtitle(int64_t nowMs) {
    auto it = mStreams.find(mSelectedIndex);
    if (it == mStreams.end()) {
        return "";
    }
    std::deque<SubtitleCue> &cues = it->second.cues;
    while (!cues.empty() && cues.front().end_ms != INT64_MAX &&
           cues.front().end_ms < nowMs - SUBTITLE_KEEP_PAST_MS) {
        cues.pop_front();
    }
    std::string text;
    for (auto &cue : cues) {
        if (cue.start_ms > nowMs) {
            break;
        }
        if (nowMs < cue.end_ms) {
            if (!text.empty()) {
                text += '\n';
            }
            text += cue.text;
        }
    }
    return text;
}

void SubtitleHandler::executeTask() {
    while (!bAbort) {
        std::string text;
        bool changed;
        {
            std::unique_lock<std::mutex> lock(mLock);
            mCond.wait_for(lock, std::chrono::milliseconds(SUBTITLE_CHECK_INTERVAL_MS));
            if (bAbort) {
                break;
            }
            double clock = getMasterClock(mPlayerLink);
            if (std::isnan(clock)) {
                continue;
            }
            text = findSubtitle(static_cast<int64_t>(clock * 1000));
            changed = bForceRefresh || text != mCurrentText;
            bForceRefresh = false;
            if (changed) {
                mCurrentText = text;
            }
        }
        if (changed) {
            notifySubtitle(text);
        }
    }
}

void SubtitleHandler::notifySubtitle(const std::string &text) {
    if (mNotifyCallback) {
        mNotifyCallback(MSG_SUBTITLE_UPDATE, 0, 0, const_cast<char *>(text.c_str()),
                        static_cast<int>(text.size() + 1));
    }
}

std::string SubtitleHandler::parseSubtitle(const uint8_t *data, int size) {
    if (!data || size < 2) {
        return "";
    }
    int len = (data[0] << 8) | data[1];
    if (len <= 0 || len > size - 2) {
        return "";
    }
    const uint8_t *text = data + 2;
    if (len >= 2 && ((text[0] == 0xFE && text[1] == 0xFF) || (text[0] == 0xFF && text[1] == 0xFE))) {
        // UTF-16 not supported
        return "";
    }
    if (len >= 3 && text[0] == 0xEF && text[1] == 0xBB && text[2] == 0xBF) {
        text += 3; // UTF-8 BOM
        len  -= 3;
    }
    std::string str(reinterpret_cast<const char *>(text), len);
    std::string result;
    for (char c : str) {
        if (c != '\r') {
            result += c;
        }
    }
    return trim(result);
}

// ass event: Layer,Style,Name,Effect,Text
std::string SubtitleHandler::assToText(const char *ass) {
    const char *p = ass;
    int command = 8;
    if (strncmp(p, "Dialogue:", 9) == 0) {
        command = 9;
    }
    for (int i = 0; i < command && p; i++) {
        p = strchr(p, ',');
        if (p) {
            p++;
        }
    }
    if (!p) {
        return "";
    }

    std::string text;
    bool inTag = false;
    for (; *p; p++) {
        char c = *p;
        if (inTag) {
            if (c == '}') {
                inTag = false;
            }
            continue;
        }
        if (c == '{') {
            inTag = true;
        } else if (c == '\\' && (p[1] == 'N' || p[1] == 'n')) {
            text += '\n';
            p++;
        } else if (c == '\\' && p[1] == 'h') {
            text += ' ';
            p++;
        } else if (c != '\r') {
            text += c;
        }
    }
    return trim(text);
}

std::string SubtitleHandler::trim(const std::string &str) {
    const char *spaces = " \t\r\n";
    size_t begin = str.find_first_not_of(spaces);
    if (begin == std::string::npos) {
        return "";
    }
    size_t end = str.find_last_not_of(spaces);
    return str.substr(begin, end - begin + 1);
}

int SubtitleHandler::stop() {
    std::lock_guard<std::mutex> lock(mLock);
    bAbort = true;
    mCond.notify_all();
    return RESULT_OK;
}

void SubtitleHandler::release() {
    if (bReleased.exchange(true)) {
        return;
    }
    stop();
    if (mThread.joinable()) {
        mThread.join();
    }
    std::lock_guard<std::mutex> lock(mLock);
    for (auto &it : mStreams) {
        if (it.second.codec_ctx) {
            avcodec_free_context(&it.second.codec_ctx);
        }
    }
    mStreams.clear();
}
