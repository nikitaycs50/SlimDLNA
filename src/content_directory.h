#ifndef CONTENT_DIRECTORY_H
#define CONTENT_DIRECTORY_H

#include "media.h"
#include <string>

// UPnP ContentDirectory service implementation
class ContentDirectory {
public:
    ContentDirectory(MediaLibrary* library);
    
    // Handle Browse action
    std::string handleBrowse(const std::string& objectId,
                             const std::string& browseFlag,
                             const std::string& filter,
                             int startingIndex,
                             int requestedCount,
                             int& numberReturned,
                             int& totalMatches);
    
    // Parse SOAP request and execute action
    std::string handleSOAPRequest(const std::string& soapAction, const std::string& body);
    
    // Handle GetSearchCapabilities
    std::string handleGetSearchCapabilities();
    
    // Handle GetSortCapabilities
    std::string handleGetSortCapabilities();
    
    // Handle GetSystemUpdateID
    std::string handleGetSystemUpdateID();
    
private:
    MediaLibrary* library_;
    
    // Generate SOAP response
    std::string generateSOAPResponse(const std::string& action,
                                    const std::string& result,
                                    int numberReturned,
                                    int totalMatches);
    
    // Extract value from SOAP XML
    std::string extractValue(const std::string& xml, const std::string& tag);
};

#endif // CONTENT_DIRECTORY_H

