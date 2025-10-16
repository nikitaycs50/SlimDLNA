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
    
    // Start DIDL item
    oss << "<item id=\"" << objectId << "\" parentID=\"0\" restricted=\"1\">\n";
    oss << "  <dc:title>" << escaped_title << "</dc:title>\n";
    oss << "  <upnp:class>object.item.videoItem</upnp:class>\n";
    
    // Add resource element with video properties
    oss << "  <res protocolInfo=\"http-get:*:" << mime_type << ":*\"";
    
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
    
    // Start DIDL-Lite document
    oss << "<DIDL-Lite xmlns=\"urn:schemas-upnp-org:metadata-1-0/DIDL-Lite/\" "
        << "xmlns:dc=\"http://purl.org/dc/elements/1.1/\" "
        << "xmlns:upnp=\"urn:schemas-upnp-org:metadata-1-0/upnp/\">\n";
    
    // Calculate range
    int endIndex = startIndex + requestedCount;
    if (requestedCount == 0 || endIndex > totalMatches) {
        endIndex = totalMatches;
    }
    
    // Add video items
    for (int i = startIndex; i < endIndex && i < totalMatches; ++i) {
        oss << videos_[i].toDIDL(i);
    }
    
    oss << "</DIDL-Lite>";
    
    return oss.str();
}

