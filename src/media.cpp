#include "media.h"
#include "utils.h"
#include <sstream>
#include <algorithm>
#include <iomanip>

VideoFile::VideoFile() 
    : size(0), mtime(0), duration_ms(0), width(0), height(0), bitrate(0) {}

std::string VideoFile::getObjectId() const {
    // Simple hash-based ID (in production, use a proper hash)
    size_t hash = std::hash<std::string>{}(path);
    return std::to_string(hash);
}

std::string VideoFile::getMimeType() const {
    return utils::getMimeType(filename);
}

std::string VideoFile::toDIDL(int objectId) const {
    std::ostringstream oss;
    
    std::string escaped_title = utils::escapeXml(filename);
    std::string mime_type = getMimeType();
    std::string url_encoded_path = utils::urlEncode(filename);
    
    // Get local IP for streaming URL
    std::string local_ip = utils::getLocalIP();
    std::string stream_url = "http://" + local_ip + ":8200/video/" + url_encoded_path;
    
    // Determine DLNA profile based on codec and container
    // For older LG TVs, we need proper DLNA.ORG_PN parameter
    std::string dlna_profile = "DLNA.ORG_PN=AVC_MP4_HP_HD_AAC"; // Default for MP4/H.264
    if (mime_type.find("mkv") != std::string::npos || mime_type.find("matroska") != std::string::npos) {
        dlna_profile = "DLNA.ORG_PN=AVC_MKV_HP_HD_AAC";
    } else if (mime_type.find("mpeg") != std::string::npos) {
        dlna_profile = "DLNA.ORG_PN=MPEG_PS_NTSC";
    } else if (mime_type.find("avi") != std::string::npos) {
        dlna_profile = "*"; // AVI doesn't have a standard DLNA profile
    }
    
    // DLNA flags for streaming (Plex-compatible flags for older LG TVs!)
    // 01700000000000000000000000000000 = streaming mode, background transfer mode, connection stalling
    std::string dlna_flags = "DLNA.ORG_FLAGS=01700000000000000000000000000000";
    std::string dlna_op = "DLNA.ORG_OP=01"; // byte-seek and time-seek supported
    
    // Build full protocolInfo
    std::string protocol_info = "http-get:*:" + mime_type + ":" + dlna_profile + ";" + dlna_op + ";" + dlna_flags;
    
    // Start DIDL item with correct parentID (videos are in container "1")
    oss << "<item id=\"" << objectId << "\" parentID=\"1\" restricted=\"1\">\n";
    oss << "  <dc:title>" << escaped_title << "</dc:title>\n";
    oss << "  <upnp:class>object.item.videoItem</upnp:class>\n";
    
    // Add additional metadata that LG TVs expect
    if (!codec.empty()) {
        oss << "  <upnp:videoCodec>" << utils::escapeXml(codec) << "</upnp:videoCodec>\n";
    }
    
    // Add resource element with full DLNA protocolInfo
    oss << "  <res protocolInfo=\"" << protocol_info << "\"";
    
    if (size > 0) {
        oss << " size=\"" << size << "\"";
    }
    
    if (duration_ms > 0) {
        oss << " duration=\"" << utils::formatDuration(duration_ms) << "\"";
    }
    
    if (width > 0 && height > 0) {
        oss << " resolution=\"" << width << "x" << height << "\"";
    }
    
    if (bitrate > 0) {
        oss << " bitrate=\"" << (bitrate / 8) << "\"";  // Convert bits to bytes
    }
    
    oss << ">" << utils::escapeXml(stream_url) << "</res>\n";
    oss << "</item>\n";
    
    return oss.str();
}

MediaLibrary::MediaLibrary() {}

void MediaLibrary::addVideo(const VideoFile& video) {
    videos_.push_back(video);
}

const std::vector<VideoFile>& MediaLibrary::getVideos() const {
    return videos_;
}

const VideoFile* MediaLibrary::getVideoByIndex(size_t index) const {
    if (index >= videos_.size()) {
        return nullptr;
    }
    return &videos_[index];
}

size_t MediaLibrary::size() const {
    return videos_.size();
}

void MediaLibrary::clear() {
    videos_.clear();
}

std::string MediaLibrary::generateBrowseResponse(int startIndex, int requestedCount, int& totalMatches) const {
    std::ostringstream oss;
    
    totalMatches = static_cast<int>(videos_.size());
    
    // Start DIDL-Lite document with DLNA namespace (critical for LG TVs!)
    oss << "<DIDL-Lite xmlns=\"urn:schemas-upnp-org:metadata-1-0/DIDL-Lite/\" "
        << "xmlns:dc=\"http://purl.org/dc/elements/1.1/\" "
        << "xmlns:upnp=\"urn:schemas-upnp-org:metadata-1-0/upnp/\" "
        << "xmlns:dlna=\"urn:schemas-dlna-org:metadata-1-0/\">\n";
    
    // Calculate range
    int endIndex = startIndex + requestedCount;
    if (requestedCount == 0 || endIndex > totalMatches) {
        endIndex = totalMatches;
    }
    
    // Add video items with proper IDs starting from 2 (container "1" is the folder)
    for (int i = startIndex; i < endIndex && i < totalMatches; ++i) {
        // Use ID starting from 2 (since 0=root, 1=All Videos container)
        oss << videos_[i].toDIDL(i + 2);
    }
    
    oss << "</DIDL-Lite>";
    
    return oss.str();
}

