#include "media.h"
#include "delivery.h"
#include "utils.h"
#include <algorithm>
#include <ctime>
#include <sstream>

std::string VideoFile::getMimeType() const {
    return utils::getMimeType(filename);
}

std::string VideoFile::toDIDL(uint32_t parent_id, const std::string& base_url, const DeliveryOptions& options,
                              bool has_thumbnail) const {
    Delivery delivery = delivery::plan(*this, options);
    std::ostringstream oss;
    
    oss << "<item id=\"" << id << "\" parentID=\"" << parent_id << "\" restricted=\"1\">"
        << "<dc:title>" << utils::escapeXml(filename) << "</dc:title>"
        << "<upnp:class>object.item.videoItem</upnp:class>";
    
    struct tm date;
    time_t modified = static_cast<time_t>(mtime);
    char date_str[32];
    if (localtime_r(&modified, &date) && strftime(date_str, sizeof(date_str), "%Y-%m-%dT%H:%M:%S", &date) > 0) {
        oss << "<dc:date>" << date_str << "</dc:date>";
    }
    
    // Previews: a larger one (JPEG_SM, up to 640x480) and a small one (JPEG_TN, up
    // to 160x160). Devices that check the format find the small one, which all
    // have to support. Devices that just take the first get the sharper one.
    std::string small = base_url + (has_thumbnail ? "/thumb/" + std::to_string(id) + "-small.jpg" : "/icon-120.jpg");
    std::string large = base_url + "/thumb/" + std::to_string(id) + ".jpg";
    auto artwork = [&](const char* profile, const std::string& url) {
        oss << "<upnp:albumArtURI";
        if (!options.simple_mode) oss << " dlna:profileID=\"" << profile << "\"";
        oss << ">" << url << "</upnp:albumArtURI>";
    };
    if (has_thumbnail) artwork("JPEG_SM", large);
    if (!has_thumbnail || !options.simple_mode) artwork("JPEG_TN", small);
    
    // This must stay the only <res>. DLNA allows the previews as further ones, but
    // some TVs then open the picture instead of playing the video
    oss << "<res protocolInfo=\"http-get:*:" << delivery.mime_type << ":"
        << (options.simple_mode ? "*" : delivery.features) << "\"";
    
    // The size and bitrate of a converted stream are not known in advance.
    // Announcing those of the original makes TVs stop early or fail to seek.
    if (!delivery.transcode) {
        if (size > 0) oss << " size=\"" << size << "\"";
        if (bitrate > 0) oss << " bitrate=\"" << (bitrate / 8) << "\""; // bytes/sec per spec
    }
    if (duration_ms > 0) {
        oss << " duration=\"" << utils::formatDuration(duration_ms) << "\"";
    }
    if (delivery.width > 0 && delivery.height > 0) {
        oss << " resolution=\"" << delivery.width << "x" << delivery.height << "\"";
    }
    
    // The URL uses the ID, not the name: file names can repeat in different
    // folders, and older TVs fail on long or non-English URLs
    oss << ">" << base_url << "/video/" << id << "." << delivery.extension << "</res>";
    
    oss << "</item>";
    return oss.str();
}

MediaLibrary::MediaLibrary(std::vector<VideoFile> videos) : videos_(std::move(videos)) {
    folders_[0]; // The scanned folder
    folder_ids_[""] = 0;
    for (size_t i = 0; i < videos_.size(); ++i) {
        videos_[i].id = createId(videos_[i].path);
        positions_[videos_[i].id] = i;
        folders_[addFolder(videos_[i].folder)].videos.push_back(videos_[i].id);
    }
    for (auto& entry : folders_) {
        std::sort(entry.second.folders.begin(), entry.second.folders.end(), [this](uint32_t a, uint32_t b) {
            return utils::naturalLess(folders_[a].name, folders_[b].name);
        });
        std::sort(entry.second.videos.begin(), entry.second.videos.end(), [this](uint32_t a, uint32_t b) {
            return utils::naturalLess(getVideoById(a)->filename, getVideoById(b)->filename);
        });
    }
}

uint32_t MediaLibrary::createId(const std::string& text) const {
    // 31 bits, because some devices store IDs as signed numbers
    uint32_t id = utils::hash(text) & 0x7FFFFFFF;
    while (id == 0 || positions_.count(id) > 0 || folders_.count(id) > 0) {
        id = (id + 1) & 0x7FFFFFFF;
    }
    return id;
}

uint32_t MediaLibrary::addFolder(const std::string& path) {
    auto existing = folder_ids_.find(path);
    if (existing != folder_ids_.end()) return existing->second;
    
    size_t slash = path.rfind('/');
    Folder folder;
    folder.parent_id = addFolder(slash == std::string::npos ? "" : path.substr(0, slash));
    folder.name = slash == std::string::npos ? path : path.substr(slash + 1);
    folder.path = path;
    folder.id = createId("folder:" + path);
    folders_[folder.parent_id].folders.push_back(folder.id);
    folder_ids_[path] = folder.id;
    folders_[folder.id] = folder;
    return folder.id;
}

const std::vector<VideoFile>& MediaLibrary::getVideos() const {
    return videos_;
}

const VideoFile* MediaLibrary::getVideoById(uint64_t object_id) const {
    if (object_id > UINT32_MAX) return nullptr;
    auto it = positions_.find(static_cast<uint32_t>(object_id));
    return it == positions_.end() ? nullptr : &videos_[it->second];
}

const Folder* MediaLibrary::getFolderById(uint64_t object_id) const {
    if (object_id > UINT32_MAX) return nullptr;
    auto it = folders_.find(static_cast<uint32_t>(object_id));
    return it == folders_.end() ? nullptr : &it->second;
}

const Folder& MediaLibrary::getFolderOf(const VideoFile& video) const {
    return folders_.at(folder_ids_.at(video.folder));
}

size_t MediaLibrary::folderCount() const {
    return folders_.size() - 1;
}

size_t MediaLibrary::size() const {
    return videos_.size();
}

std::vector<const VideoFile*> MediaLibrary::inDisplayOrder(bool folders) const {
    std::vector<const VideoFile*> videos;
    for (const auto& video : videos_) videos.push_back(&video);
    if (folders) {
        std::stable_sort(videos.begin(), videos.end(), [](const VideoFile* a, const VideoFile* b) {
            return a->folder != b->folder ? utils::naturalLess(a->folder, b->folder)
                                          : utils::naturalLess(a->filename, b->filename);
        });
    }
    return videos;
}
