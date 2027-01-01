#ifndef CONTENT_DIRECTORY_H
#define CONTENT_DIRECTORY_H

#include "server_state.h"
#include "soap.h"
#include <string>
#include <vector>

// UPnP ContentDirectory:1 service: lets devices list the videos
class ContentDirectory {
public:
    explicit ContentDirectory(const ServerState& state);
    
    // Execute an action. base_url is how the requesting device reaches this server
    soap::Reply handleAction(const std::string& action, const std::string& body, const std::string& base_url) const;
    
private:
    const ServerState& state_;
    
    soap::Reply handleBrowse(const std::string& body, const std::string& base_url) const;
    soap::Reply handleSearch(const std::string& body, const std::string& base_url) const;
    
    // Sort the given videos, cut out the requested page and build the reply.
    // The folders come first
    soap::Reply list(const std::string& action, const MediaLibrary& library, const std::vector<const Folder*>& folders,
                     std::vector<const VideoFile*> videos, const std::string& body, const std::string& base_url) const;
    
    std::string videoXml(const MediaLibrary& library, const VideoFile& video, const std::string& base_url) const;
    std::string folderXml(const MediaLibrary& library, const Folder& folder, const std::string& base_url) const;
    
    // Wrap DIDL-Lite content in a Browse or Search reply
    soap::Reply listReply(const std::string& action, const std::string& items, size_t returned, size_t total) const;
};

#endif // CONTENT_DIRECTORY_H
