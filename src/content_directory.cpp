#include "content_directory.h"
#include "utils.h"
#include <iostream>
#include <sstream>

ContentDirectory::ContentDirectory(MediaLibrary* library)
    : library_(library) {}

std::string ContentDirectory::extractValue(const std::string& xml, const std::string& tag) {
    std::string start_tag = "<" + tag + ">";
    std::string end_tag = "</" + tag + ">";
    
    size_t start = xml.find(start_tag);
    if (start == std::string::npos) return "";
    
    start += start_tag.length();
    size_t end = xml.find(end_tag, start);
    if (end == std::string::npos) return "";
    
    return xml.substr(start, end - start);
}

std::string ContentDirectory::handleBrowse(const std::string& objectId,
                                          const std::string& browseFlag,
                                          const std::string& /*filter*/,
                                          int startingIndex,
                                          int requestedCount,
                                          int& numberReturned,
                                          int& totalMatches) {
    if (utils::verboseLevel >= 2) {
        std::cout << utils::colors::CYAN << "  📂 Browse: ObjectID=\"" << objectId 
                  << "\", Flag=\"" << browseFlag
                  << "\", Start=" << startingIndex 
                  << ", Count=" << requestedCount << utils::colors::RESET << std::endl;
    }
    
    std::ostringstream didl;
    
    // Handle BrowseMetadata vs BrowseDirectChildren (Plex compatibility)
    bool isMetadata = (browseFlag == "BrowseMetadata");
    
    // Handle root container (ObjectID = "0")
    if (objectId == "0" || objectId.empty()) {
        // Include DLNA namespace for older LG TVs (critical!)
        didl << "<DIDL-Lite xmlns=\"urn:schemas-upnp-org:metadata-1-0/DIDL-Lite/\" "
             << "xmlns:dc=\"http://purl.org/dc/elements/1.1/\" "
             << "xmlns:upnp=\"urn:schemas-upnp-org:metadata-1-0/upnp/\" "
             << "xmlns:dlna=\"urn:schemas-dlna-org:metadata-1-0/\">\n";
        
        if (isMetadata) {
            // BrowseMetadata: Return metadata about the root itself
            totalMatches = 1;
            numberReturned = 1;
            didl << "  <container id=\"0\" parentID=\"-1\" restricted=\"1\" searchable=\"1\">\n"
                 << "    <dc:title>Root</dc:title>\n"
                 << "    <upnp:class>object.container</upnp:class>\n"
                 << "    <upnp:childCount>1</upnp:childCount>\n"
                 << "  </container>\n";
        } else {
            // BrowseDirectChildren: Return child containers (Plex-style hierarchy)
            totalMatches = 1;
            numberReturned = 1;
            didl << "  <container id=\"1\" parentID=\"0\" restricted=\"1\" searchable=\"0\">\n"
                 << "    <dc:title>All Videos</dc:title>\n"
                 << "    <upnp:class>object.container.storageFolder</upnp:class>\n"
                 << "    <upnp:writeStatus>NOT_WRITABLE</upnp:writeStatus>\n"
                 << "    <upnp:storageUsed>-1</upnp:storageUsed>\n"
                 << "    <upnp:childCount>" << library_->size() << "</upnp:childCount>\n"
                 << "  </container>\n";
        }
        
        didl << "</DIDL-Lite>";
        
        if (utils::verboseLevel >= 2) {
            std::cout << utils::colors::GREEN << "  ✓ Returning root "
                      << (isMetadata ? "metadata" : "container (1 folder with " + std::to_string(library_->size()) + " videos)") 
                      << utils::colors::RESET << std::endl;
        }
    }
    // Handle video list (ObjectID = "1")  
    else if (objectId == "1") {
        didl << "<DIDL-Lite xmlns=\"urn:schemas-upnp-org:metadata-1-0/DIDL-Lite/\" "
             << "xmlns:dc=\"http://purl.org/dc/elements/1.1/\" "
             << "xmlns:upnp=\"urn:schemas-upnp-org:metadata-1-0/upnp/\" "
             << "xmlns:dlna=\"urn:schemas-dlna-org:metadata-1-0/\">\n";
        
        if (isMetadata) {
            // BrowseMetadata: Return metadata about the "All Videos" container
            totalMatches = 1;
            numberReturned = 1;
            didl << "  <container id=\"1\" parentID=\"0\" restricted=\"1\" searchable=\"0\">\n"
                 << "    <dc:title>All Videos</dc:title>\n"
                 << "    <upnp:class>object.container.storageFolder</upnp:class>\n"
                 << "    <upnp:writeStatus>NOT_WRITABLE</upnp:writeStatus>\n"
                 << "    <upnp:storageUsed>-1</upnp:storageUsed>\n"
                 << "    <upnp:childCount>" << library_->size() << "</upnp:childCount>\n"
                 << "  </container>\n";
        } else {
            // BrowseDirectChildren: Return actual video items
            std::string videoList = library_->generateBrowseResponse(startingIndex, requestedCount, totalMatches);
            // Extract just the items (skip the outer DIDL-Lite tags from library response)
            size_t start = videoList.find("<item");
            size_t end = videoList.rfind("</item>");
            if (start != std::string::npos && end != std::string::npos) {
                didl << videoList.substr(start, end - start + 7); // +7 for "</item>"
            }
            
            // Calculate number returned
            int endIdx = startingIndex + requestedCount;
            if (requestedCount == 0 || endIdx > totalMatches) {
                endIdx = totalMatches;
            }
            numberReturned = endIdx - startingIndex;
        }
        
        didl << "</DIDL-Lite>";
        
        if (utils::verboseLevel >= 3) {
            std::cout << utils::colors::GREEN << "  ✓ Returning " 
                      << (isMetadata ? "container metadata" : std::to_string(numberReturned) + " videos (of " + std::to_string(totalMatches) + " total)")
                      << utils::colors::RESET << std::endl;
        }
    }
    // Unknown ObjectID
    else {
        totalMatches = 0;
        numberReturned = 0;
        didl << "<DIDL-Lite xmlns=\"urn:schemas-upnp-org:metadata-1-0/DIDL-Lite/\" "
             << "xmlns:dc=\"http://purl.org/dc/elements/1.1/\" "
             << "xmlns:upnp=\"urn:schemas-upnp-org:metadata-1-0/upnp/\" "
             << "xmlns:dlna=\"urn:schemas-dlna-org:metadata-1-0/\">\n"
             << "</DIDL-Lite>";
        
        if (utils::verboseLevel >= 1) {
            std::cout << utils::colors::YELLOW << "  ⚠ Unknown ObjectID: " << objectId << utils::colors::RESET << std::endl;
        }
    }
    
    return didl.str();
}

std::string ContentDirectory::generateSOAPResponse(const std::string& action,
                                                   const std::string& result,
                                                   int numberReturned,
                                                   int totalMatches) {
    // Escape the DIDL-Lite XML for inclusion in SOAP
    std::string escaped_result = utils::escapeXml(result);
    
    std::ostringstream soap;
    soap << "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
         << "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
         << "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\">\n"
         << "  <s:Body>\n"
         << "    <u:" << action << "Response xmlns:u=\"urn:schemas-upnp-org:service:ContentDirectory:1\">\n"
         << "      <Result>" << escaped_result << "</Result>\n"
         << "      <NumberReturned>" << numberReturned << "</NumberReturned>\n"
         << "      <TotalMatches>" << totalMatches << "</TotalMatches>\n"
         << "      <UpdateID>0</UpdateID>\n"
         << "    </u:" << action << "Response>\n"
         << "  </s:Body>\n"
         << "</s:Envelope>";
    
    return soap.str();
}

std::string ContentDirectory::handleSOAPRequest(const std::string& soapAction, const std::string& body) {
    if (utils::verboseLevel >= 2) {
        std::cout << utils::colors::GREY << "  🔧 SOAP: " << soapAction << utils::colors::RESET << std::endl;
    }
    
    // Verbose: Print SOAP request body
    if (utils::verboseLevel >= 3) {
        std::cout << utils::colors::BLUE << "  📥 SOAP Request Body:" << utils::colors::RESET << std::endl;
        std::cout << utils::colors::GREY << body << utils::colors::RESET << std::endl;
    }
    
    // Check if it's a Browse action
    if (soapAction.find("Browse") != std::string::npos) {
        // Extract parameters from SOAP body
        std::string objectId = extractValue(body, "ObjectID");
        std::string browseFlag = extractValue(body, "BrowseFlag");
        std::string filter = extractValue(body, "Filter");
        
        std::string startingIndexStr = extractValue(body, "StartingIndex");
        std::string requestedCountStr = extractValue(body, "RequestedCount");
        
        int startingIndex = startingIndexStr.empty() ? 0 : std::stoi(startingIndexStr);
        int requestedCount = requestedCountStr.empty() ? 0 : std::stoi(requestedCountStr);
        
        int numberReturned = 0;
        int totalMatches = 0;
        
        std::string result = handleBrowse(objectId, browseFlag, filter,
                                         startingIndex, requestedCount,
                                         numberReturned, totalMatches);
        
        std::string response = generateSOAPResponse("Browse", result, numberReturned, totalMatches);
        
        // Verbose: Print SOAP response
        if (utils::verboseLevel >= 3) {
            std::cout << utils::colors::BLUE << "  📤 SOAP Response:" << utils::colors::RESET << std::endl;
            std::cout << utils::colors::GREY << response << utils::colors::RESET << std::endl;
        }
        
        return response;
    }
    // Handle GetSearchCapabilities
    else if (soapAction.find("GetSearchCapabilities") != std::string::npos) {
        return handleGetSearchCapabilities();
    }
    // Handle GetSortCapabilities
    else if (soapAction.find("GetSortCapabilities") != std::string::npos) {
        return handleGetSortCapabilities();
    }
    // Handle GetSystemUpdateID
    else if (soapAction.find("GetSystemUpdateID") != std::string::npos) {
        return handleGetSystemUpdateID();
    }
    
    // Default empty response for unknown actions
    std::cout << utils::colors::YELLOW << "  ⚠ Unknown SOAP action: " << soapAction << utils::colors::RESET << std::endl;
    return "<?xml version=\"1.0\"?><s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\"><s:Body></s:Body></s:Envelope>";
}

std::string ContentDirectory::handleGetSearchCapabilities() {
    if (utils::verboseLevel >= 3) {
        std::cout << utils::colors::CYAN << "  → GetSearchCapabilities" << utils::colors::RESET << std::endl;
    }
    
    std::ostringstream soap;
    soap << "<?xml version=\"1.0\"?>\n"
         << "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
         << "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\">\n"
         << "  <s:Body>\n"
         << "    <u:GetSearchCapabilitiesResponse xmlns:u=\"urn:schemas-upnp-org:service:ContentDirectory:1\">\n"
         << "      <SearchCaps></SearchCaps>\n"
         << "    </u:GetSearchCapabilitiesResponse>\n"
         << "  </s:Body>\n"
         << "</s:Envelope>";
    
    std::string result = soap.str();
    
    if (utils::verboseLevel >= 3) {
        std::cout << utils::colors::BLUE << "  📤 GetSearchCapabilities Response:" << utils::colors::RESET << std::endl;
        std::cout << utils::colors::GREY << result << utils::colors::RESET << std::endl;
    }
    
    return result;
}

std::string ContentDirectory::handleGetSortCapabilities() {
    if (utils::verboseLevel >= 3) {
        std::cout << utils::colors::CYAN << "  → GetSortCapabilities" << utils::colors::RESET << std::endl;
    }
    
    // Plex-style sort capabilities for older TV compatibility
    std::string sortCaps = "dc:title,dc:date,upnp:class,upnp:originalTrackNumber";
    
    std::ostringstream soap;
    soap << "<?xml version=\"1.0\"?>\n"
         << "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
         << "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\">\n"
         << "  <s:Body>\n"
         << "    <u:GetSortCapabilitiesResponse xmlns:u=\"urn:schemas-upnp-org:service:ContentDirectory:1\">\n"
         << "      <SortCaps>" << sortCaps << "</SortCaps>\n"
         << "    </u:GetSortCapabilitiesResponse>\n"
         << "  </s:Body>\n"
         << "</s:Envelope>";
    
    std::string result = soap.str();
    
    if (utils::verboseLevel >= 3) {
        std::cout << utils::colors::BLUE << "  📤 GetSortCapabilities Response:" << utils::colors::RESET << std::endl;
        std::cout << utils::colors::GREY << result << utils::colors::RESET << std::endl;
    }
    
    return result;
}

std::string ContentDirectory::handleGetSystemUpdateID() {
    if (utils::verboseLevel >= 3) {
        std::cout << utils::colors::CYAN << "  → GetSystemUpdateID" << utils::colors::RESET << std::endl;
    }
    
    std::ostringstream soap;
    soap << "<?xml version=\"1.0\"?>\n"
         << "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
         << "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\">\n"
         << "  <s:Body>\n"
         << "    <u:GetSystemUpdateIDResponse xmlns:u=\"urn:schemas-upnp-org:service:ContentDirectory:1\">\n"
         << "      <Id>0</Id>\n"
         << "    </u:GetSystemUpdateIDResponse>\n"
         << "  </s:Body>\n"
         << "</s:Envelope>";
    
    std::string result = soap.str();
    
    if (utils::verboseLevel >= 3) {
        std::cout << utils::colors::BLUE << "  📤 GetSystemUpdateID Response:" << utils::colors::RESET << std::endl;
        std::cout << utils::colors::GREY << result << utils::colors::RESET << std::endl;
    }
    
    return result;
}

