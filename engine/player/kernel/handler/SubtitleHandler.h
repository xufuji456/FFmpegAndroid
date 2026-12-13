/**
 * Note: Handler of subtitle: decode subtitle, sync with master clock, send to business layer
 * Date: 2026/12/13
 * Author: frank
 */

#ifndef SUBTITLE_HANDLER_H
#define SUBTITLE_HANDLER_H

#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <string>

#include "common/BaseThread.h"
#include "common/NextPlayerDefine.h"
#include "NextStructDefine.h"

extern "C" {
#include "libavcodec/avcodec.h"
}

class SubtitleHandler : public BaseThread {
public:
    SubtitleHandler(const sp<PlayerLink> &pLink, NotifyCallback notifyCb, const char *threadName);

    ~SubtitleHandler() override;

    int prepare(const sp<MediaInfo> &mediaInfo);

    // Called by parse thread: decode packet
    void putPacket(const AVPacket *pkt);

    // Called on seeking: drop all decoded subtitles
    void flush();

    // streamIndex < 0: disable subtitle
    int selectTrack(int streamIndex);

    int getSelectedTrack();

    void executeTask() override;

    int stop();

    void release();

private:
    struct SubtitleCue {
        int64_t start_ms = 0;
        int64_t end_ms   = 0; // INT64_MAX: until next cue
        std::string text;
    };

    struct SubtitleStream {
        AVCodecContext *codec_ctx = nullptr;
        bool builtinSubDecoder    = false; // parse subtitle with myself
        AVRational time_base{1, 1000};
        std::deque<SubtitleCue> cues;
    };

    std::string findSubtitle(int64_t nowMs);

    void notifySubtitle(const std::string &text);

    static std::string assToText(const char *ass);

    static std::string trim(const std::string &str);

    static void addCue(SubtitleStream &stream, SubtitleCue &&cue);

    static std::string parseSubtitle(const uint8_t *data, int size);

private:
    int mSelectedIndex{-1};
    bool bForceRefresh{false};
    std::string mCurrentText;
    std::atomic_bool bReleased{false};

    std::mutex mLock;
    sp<PlayerLink> mPlayerLink;
    std::condition_variable mCond;
    NotifyCallback mNotifyCallback;
    std::map<int, SubtitleStream> mStreams;
};

#endif //SUBTITLE_HANDLER_H
