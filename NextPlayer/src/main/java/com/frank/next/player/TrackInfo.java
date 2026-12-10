package com.frank.next.player;

import androidx.annotation.NonNull;

/**
 * Note: media tracks, filled by native
 * Date: 2026/12/10
 * Author: frank
 */
public class TrackInfo {

    // same as AVMediaType
    public static final int TRACK_TYPE_UNKNOWN  = -1;
    public static final int TRACK_TYPE_VIDEO    = 0;
    public static final int TRACK_TYPE_AUDIO    = 1;
    public static final int TRACK_TYPE_DATA     = 2;
    public static final int TRACK_TYPE_SUBTITLE = 3;

    public int trackType   = TRACK_TYPE_UNKNOWN;
    public int streamIndex = -1;
    public String codecName;
    public long bitRate;

    // video
    public int width;
    public int height;
    public int rotation;
    public int frameRate;

    // audio
    public int channels;
    public int sampleRate;

    // audio/subtitle
    public String language;

    public TrackInfo() {
    }

    public static String typeToString(int trackType) {
        switch (trackType) {
            case TRACK_TYPE_VIDEO:
                return "video";
            case TRACK_TYPE_AUDIO:
                return "audio";
            case TRACK_TYPE_DATA:
                return "data";
            case TRACK_TYPE_SUBTITLE:
                return "subtitle";
            default:
                return "unknown";
        }
    }

    @NonNull
    @Override
    public String toString() {
        StringBuilder sb = new StringBuilder();
        sb.append("TrackInfo{type=").append(typeToString(trackType))
                .append(", index=").append(streamIndex)
                .append(", codec=").append(codecName)
                .append(", bitRate=").append(bitRate);
        if (trackType == TRACK_TYPE_VIDEO) {
            sb.append(", size=").append(width).append("x").append(height)
                    .append(", rotation=").append(rotation)
                    .append(", fps=").append(frameRate);
        } else if (trackType == TRACK_TYPE_AUDIO) {
            sb.append(", channels=").append(channels)
                    .append(", sampleRate=").append(sampleRate);
        }
        if (language != null && !language.isEmpty()) {
            sb.append(", language=").append(language);
        }
        return sb.append('}').toString();
    }
}
