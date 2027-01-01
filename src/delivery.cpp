#include "delivery.h"
#include "utils.h"
#include <algorithm>

namespace delivery {

// DLNA v1.5 + connection stalling + background transfer + streaming transfer
static const char* const DLNA_FLAGS = "DLNA.ORG_FLAGS=01700000000000000000000000000000";

// Converted streams: H.264 Main/High + AC-3 in a plain 188-byte MPEG transport
// stream, i.e. the same thing as an HD TV broadcast
static const char* const TS_MAIN_PROFILE = "AVC_TS_MP_HD_AC3_ISO";
static const char* const TS_HIGH_PROFILE = "AVC_TS_HP_HD_AC3_ISO";

static bool isMp4(const VideoFile& v) {
    return v.container.find("mp4") != std::string::npos && v.getMimeType() == "video/mp4";
}

static bool isMpegPS(const VideoFile& v) {
    return v.container == "mpeg";
}

// H.264 that the hardware decoder of an older HD TV can handle
static bool isTvH264(const VideoFile& v) {
    return v.codec == "h264" && v.yuv420p8 && !v.rotated &&
           v.h264_profile > 0 && v.h264_profile <= 100 && v.h264_level > 0 && v.h264_level <= 41 &&
           v.width <= MAX_WIDTH && v.height <= 1088;
}

static bool canPlayDirectly(const VideoFile& v) {
    if (isMp4(v) && isTvH264(v)) {
        return v.audio_codec.empty() || v.audio_codec == "ac3" || v.audio_codec == "mp3" ||
               (v.audio_codec == "aac" && v.audio_channels <= 2);
    }
    if (isMpegPS(v) && (v.codec == "mpeg2video" || v.codec == "mpeg1video")) {
        return v.audio_codec.empty() || v.audio_codec == "ac3" || v.audio_codec == "mp2";
    }
    return false;
}

// DLNA profile of an original file, or "" when none is certain to be right.
// A wrong profile is worse than none: TVs refuse files that do not match it.
static std::string originalProfile(const VideoFile& v) {
    if (isMp4(v) && isTvH264(v) && v.audio_codec == "aac" && v.audio_channels <= 2) {
        if (v.h264_profile == 100) return "AVC_MP4_HP_HD_AAC";
        if (v.h264_profile == 77) {
            if (v.width <= 720 && v.height <= 576) return "AVC_MP4_MP_SD_AAC_MULT5";
            return v.height <= 720 ? "AVC_MP4_MP_HD_720p_AAC" : "AVC_MP4_MP_HD_1080i_AAC";
        }
    }
    if (isMpegPS(v) && v.codec == "mpeg2video" && v.width <= 720 && canPlayDirectly(v)) {
        if (v.height == 576 || v.height == 288) return "MPEG_PS_PAL";
        if (v.height == 480 || v.height == 240) return "MPEG_PS_NTSC";
    }
    return "";
}

static std::string buildFeatures(const std::string& profile, const char* op, bool converted) {
    return (profile.empty() ? "" : "DLNA.ORG_PN=" + profile + ";") + "DLNA.ORG_OP=" + op +
           ";DLNA.ORG_CI=" + (converted ? "1" : "0") + ";" + DLNA_FLAGS;
}

Delivery plan(const VideoFile& video, const DeliveryOptions& options) {
    Delivery d;
    d.width = video.width;
    d.height = video.height;
    d.copy_video = false;
    d.transcode = options.transcode == TranscodeMode::Always ||
                  (options.transcode == TranscodeMode::Auto && !canPlayDirectly(video));
    
    if (!d.transcode) {
        d.mime_type = video.getMimeType();
        size_t dot = video.filename.find_last_of('.');
        d.extension = dot == std::string::npos ? "mp4" : utils::toLower(video.filename.substr(dot + 1));
        d.features = buildFeatures(originalProfile(video), "01", false); // 01 = byte ranges
        return d;
    }
    
    // Only the container or the audio is the problem: keep the picture untouched.
    // Restricted to containers that store the timestamps an MPEG-TS needs.
    d.copy_video = options.transcode == TranscodeMode::Auto && isTvH264(video) &&
                   (video.container.find("matroska") != std::string::npos ||
                    video.container.find("mp4") != std::string::npos || video.container == "flv");
    
    if (!d.copy_video && d.width > 0 && d.height > 0) {
        if (video.rotated) std::swap(d.width, d.height);
        double scale = std::min({1.0, (double)MAX_WIDTH / d.width, (double)MAX_HEIGHT / d.height});
        d.width = std::max(2, (int)(d.width * scale + 0.5) / 2 * 2);
        d.height = std::max(2, (int)(d.height * scale + 0.5) / 2 * 2);
    }
    
    d.mime_type = "video/mpeg";
    d.extension = "ts";
    // 10 = time-based seeking. The size of a converted stream is not known in
    // advance, so byte ranges cannot be offered.
    d.features = buildFeatures(d.copy_video && video.h264_profile == 100 ? TS_HIGH_PROFILE : TS_MAIN_PROFILE,
                               video.duration_ms > 0 ? "10" : "00", true);
    return d;
}

std::string sourceProtocolInfo(const DeliveryOptions& options) {
    std::string result;
    auto add = [&result](const std::string& mime, const std::string& parameters) {
        if (!result.empty()) result += ",";
        result += "http-get:*:" + mime + ":" + parameters;
    };
    
    if (!options.simple_mode) {
        for (const char* pn : {"AVC_MP4_HP_HD_AAC", "AVC_MP4_MP_SD_AAC_MULT5", "AVC_MP4_MP_HD_720p_AAC", "AVC_MP4_MP_HD_1080i_AAC"}) {
            add("video/mp4", std::string("DLNA.ORG_PN=") + pn);
        }
        for (const char* pn : {TS_MAIN_PROFILE, TS_HIGH_PROFILE, "MPEG_PS_PAL", "MPEG_PS_NTSC"}) {
            add("video/mpeg", std::string("DLNA.ORG_PN=") + pn);
        }
        add("image/jpeg", "DLNA.ORG_PN=JPEG_TN");
        add("image/jpeg", "DLNA.ORG_PN=JPEG_SM");
    }
    for (const char* mime : {"video/mp4", "video/mpeg", "video/x-matroska", "video/x-msvideo", "video/quicktime",
                             "video/x-ms-wmv", "video/x-flv", "video/webm", "image/jpeg", "image/png"}) {
        add(mime, "*");
    }
    return result;
}

} // namespace delivery
