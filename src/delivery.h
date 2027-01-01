#ifndef DELIVERY_H
#define DELIVERY_H

#include "media.h"
#include <string>

// How videos are sent to devices, chosen on the command line
enum class TranscodeMode {
    Auto,   // Send TV-compatible files as they are, convert everything else (default)
    Always, // Re-encode every file (-t)
    Never   // Always send the original file (-nt)
};

struct DeliveryOptions {
    TranscodeMode transcode = TranscodeMode::Auto;
    bool simple_mode = false; // Do not announce any DLNA profiles (-s)
    bool folders = true;      // Show the folders of the disk instead of one list (--flat)
};

// How one video is sent. The listing (DIDL-Lite) and the HTTP response are both
// built from this, so what a TV is promised always matches what it receives.
struct Delivery {
    bool transcode;           // Run FFmpeg instead of sending the file
    bool copy_video;          // When transcoding: keep the video, convert only container and audio
    std::string mime_type;
    std::string extension;    // For the URL. Some TVs look at it instead of the MIME type
    std::string features;     // DLNA parameters: 4th field of protocolInfo, contentFeatures header
    int width;                // Size of the picture the TV receives
    int height;
};

namespace delivery {

// Limits for converted video: H.264 level 4.0, understood by practically every HD TV
constexpr int MAX_WIDTH = 1920;
constexpr int MAX_HEIGHT = 1080;

Delivery plan(const VideoFile& video, const DeliveryOptions& options);

// Comma-separated list of everything the server can send (for GetProtocolInfo)
std::string sourceProtocolInfo(const DeliveryOptions& options);

} // namespace delivery

#endif // DELIVERY_H
