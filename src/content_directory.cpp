#include "content_directory.h"
#include "utils.h"
#include <algorithm>
#include <iostream>
#include <sstream>

static const char* const SERVICE = "ContentDirectory";

// Old LG TVs reject servers with an empty SearchCaps, so Search is implemented
static const char* const SEARCH_CAPS = "dc:title,upnp:class";
static const char* const SORT_CAPS = "dc:title,dc:date";

ContentDirectory::ContentDirectory(const ServerState& state) : state_(state) {}

soap::Reply ContentDirectory::handleAction(const std::string& action, const std::string& body,
                                           const std::string& base_url) const {
    if (action == "Browse") {
        return handleBrowse(body, base_url);
    }
    if (action == "Search") {
        return handleSearch(body, base_url);
    }
    if (action == "GetSearchCapabilities") {
        return soap::success(SERVICE, action, std::string("<SearchCaps>") + SEARCH_CAPS + "</SearchCaps>");
    }
    if (action == "GetSortCapabilities") {
        return soap::success(SERVICE, action, std::string("<SortCaps>") + SORT_CAPS + "</SortCaps>");
    }
    if (action == "GetSystemUpdateID") {
        return soap::success(SERVICE, action, "<Id>" + std::to_string(state_.updateId()) + "</Id>");
    }
    if (action == "X_GetFeatureList") {
        // Samsung extension: tells the TV which container holds the videos
        return soap::success(SERVICE, action, "<FeatureList>" + utils::escapeXml(
            "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
            "<Features xmlns=\"urn:schemas-upnp-org:av:avs\" "
            "xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\" "
            "xsi:schemaLocation=\"urn:schemas-upnp-org:av:avs http://www.upnp.org/schemas/av/avs.xsd\">"
            "<Feature name=\"samsung.com_BASICVIEW\" version=\"1\">"
            "<container id=\"0\" type=\"object.item.videoItem\"/>"
            "</Feature></Features>") + "</FeatureList>");
    }
    
    if (utils::verboseLevel >= 1) {
        utils::Log() << utils::colors::YELLOW << "  ⚠ Unsupported ContentDirectory action: " << action
                  << utils::colors::RESET << std::endl;
    }
    return soap::fault(401, "Invalid Action");
}

std::string ContentDirectory::videoXml(const MediaLibrary& library, const VideoFile& video,
                                       const std::string& base_url) const {
    DeliveryOptions options = state_.options();
    return video.toDIDL(options.folders ? library.getFolderOf(video).id : 0, base_url, options, state_.hasThumbnails());
}

std::string ContentDirectory::folderXml(const MediaLibrary& library, const Folder& folder,
                                        const std::string& base_url) const {
    DeliveryOptions options = state_.options();
    size_t children = options.folders ? folder.folders.size() + folder.videos.size() : library.size();
    std::string xml = "<container id=\"" + std::to_string(folder.id) + "\" parentID=\"" +
        (folder.id == 0 ? "-1" : std::to_string(folder.parent_id)) + "\" restricted=\"1\" searchable=\"1\" childCount=\"" +
        std::to_string(children) + "\"><dc:title>" + (folder.id == 0 ? "Root" : utils::escapeXml(folder.name)) +
        "</dc:title><upnp:class>object.container.storageFolder</upnp:class>";
    
    // Show the first video in the folder or its subfolders as the folder picture
    if (folder.id != 0 && state_.hasThumbnails()) {
        const Folder* source = &folder;
        while (source->videos.empty()) source = library.getFolderById(source->folders.front());
        xml += std::string("<upnp:albumArtURI") + (options.simple_mode ? "" : " dlna:profileID=\"JPEG_SM\"") + ">" +
               base_url + "/thumb/" + std::to_string(source->videos.front()) + ".jpg</upnp:albumArtURI>";
    }
    return xml + "<upnp:storageUsed>-1</upnp:storageUsed><upnp:writeStatus>NOT_WRITABLE</upnp:writeStatus></container>";
}

soap::Reply ContentDirectory::handleBrowse(const std::string& body, const std::string& base_url) const {
    std::string object_id = soap::argument(body, "ObjectID");
    auto library = state_.library();
    
    uint64_t id = 0;
    if (!object_id.empty() && !utils::parseUInt(object_id, id)) {
        return soap::fault(701, "No such object");
    }
    const Folder* folder = library->getFolderById(id);
    const VideoFile* video = library->getVideoById(id);
    if (!folder && !video) {
        return soap::fault(701, "No such object");
    }
    
    if (soap::argument(body, "BrowseFlag") == "BrowseMetadata") {
        return listReply("Browse", folder ? folderXml(*library, *folder, base_url) : videoXml(*library, *video, base_url), 1, 1);
    }
    if (video) {
        return listReply("Browse", "", 0, 0); // A video has no children
    }
    
    std::vector<const Folder*> folders;
    std::vector<const VideoFile*> videos;
    if (state_.options().folders) {
        for (uint32_t child : folder->folders) folders.push_back(library->getFolderById(child));
        for (uint32_t child : folder->videos) videos.push_back(library->getVideoById(child));
    } else {
        // One list with the most recent video first, for TVs that have trouble with folders
        for (const auto& entry : library->getVideos()) videos.push_back(&entry);
    }
    return list("Browse", *library, folders, std::move(videos), body, base_url);
}

soap::Reply ContentDirectory::handleSearch(const std::string& body, const std::string& base_url) const {
    std::string criteria = utils::toLower(soap::argument(body, "SearchCriteria"));
    auto library = state_.library();
    
    // Search includes all subfolders
    uint64_t container = 0;
    utils::parseUInt(soap::argument(body, "ContainerID"), container);
    const Folder* folder = library->getFolderById(container);
    if (!folder) {
        return soap::fault(710, "No such container");
    }
    std::string prefix = folder->id == 0 ? "" : folder->path + "/";
    
    // TVs search by class ("all videos", "all music"), sometimes also by title.
    // That is all we support, not the complete UPnP search grammar.
    bool wants_videos = criteria.find("upnp:class") == std::string::npos ||
                        criteria.find("object.item.videoitem") != std::string::npos ||
                        criteria.find("\"object.item\"") != std::string::npos;
    
    std::string title;
    size_t pos = criteria.find("dc:title contains \"");
    if (pos != std::string::npos) {
        pos += 19;
        title = criteria.substr(pos, criteria.find('"', pos) - pos);
    }
    
    std::vector<const VideoFile*> videos;
    for (const auto& video : library->getVideos()) {
        if (wants_videos && (video.folder + "/").compare(0, prefix.size(), prefix) == 0 &&
            utils::toLower(video.filename).find(title) != std::string::npos) {
            videos.push_back(&video);
        }
    }
    return list("Search", *library, {}, std::move(videos), body, base_url);
}

soap::Reply ContentDirectory::list(const std::string& action, const MediaLibrary& library,
                                   const std::vector<const Folder*>& folders, std::vector<const VideoFile*> videos,
                                   const std::string& body, const std::string& base_url) const {
    // Only the first supported key counts, e.g. "+dc:title,-dc:date"
    std::istringstream keys(soap::argument(body, "SortCriteria"));
    std::string key;
    while (std::getline(keys, key, ',')) {
        key = utils::trim(key);
        bool descending = !key.empty() && key[0] == '-';
        if (!key.empty() && (key[0] == '-' || key[0] == '+')) key.erase(0, 1);
        if (key != "dc:title" && key != "dc:date") continue;
        
        std::stable_sort(videos.begin(), videos.end(), [&](const VideoFile* a, const VideoFile* b) {
            if (descending) std::swap(a, b);
            return key == "dc:date" ? a->mtime < b->mtime : utils::naturalLess(a->filename, b->filename);
        });
        break;
    }
    
    // RequestedCount 0 means "everything", and so does any number that is too
    // large: TVs commonly send 4294967295
    uint64_t start = 0;
    uint64_t count = 0;
    std::string start_str = soap::argument(body, "StartingIndex");
    if (!start_str.empty() && !utils::parseUInt(start_str, start)) {
        return soap::fault(402, "Invalid Args");
    }
    if (!utils::parseUInt(soap::argument(body, "RequestedCount"), count)) count = 0;
    
    uint64_t total = folders.size() + videos.size();
    start = std::min(start, total);
    if (count == 0 || count > total - start) count = total - start;
    
    std::string items;
    for (uint64_t i = start; i < start + count; ++i) {
        items += i < folders.size() ? folderXml(library, *folders[i], base_url)
                                    : videoXml(library, *videos[i - folders.size()], base_url);
    }
    return listReply(action, items, count, total);
}

soap::Reply ContentDirectory::listReply(const std::string& action, const std::string& items, size_t returned,
                                        size_t total) const {
    if (utils::verboseLevel >= 2) {
        utils::Log() << utils::colors::GREEN << "  ✓ " << action << ": returning " << returned << " of " << total
                  << utils::colors::RESET << std::endl;
    }
    
    // The DLNA namespace is required by older LG TVs
    std::string didl =
        "<DIDL-Lite xmlns=\"urn:schemas-upnp-org:metadata-1-0/DIDL-Lite/\" "
        "xmlns:dc=\"http://purl.org/dc/elements/1.1/\" "
        "xmlns:upnp=\"urn:schemas-upnp-org:metadata-1-0/upnp/\" "
        "xmlns:dlna=\"urn:schemas-dlna-org:metadata-1-0/\">" + items + "</DIDL-Lite>";
    
    return soap::success(SERVICE, action,
        "<Result>" + utils::escapeXml(didl) + "</Result>"
        "<NumberReturned>" + std::to_string(returned) + "</NumberReturned>"
        "<TotalMatches>" + std::to_string(total) + "</TotalMatches>"
        "<UpdateID>" + std::to_string(state_.updateId()) + "</UpdateID>");
}
