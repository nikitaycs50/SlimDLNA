#include "soap.h"
#include "utils.h"

namespace soap {

// No whitespace between elements: some old TV parsers trip over text nodes
static const char* const ENVELOPE_START =
    "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
    "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
    "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body>";
static const char* const ENVELOPE_END = "</s:Body></s:Envelope>";

std::string actionName(const std::string& header, const std::string& body) {
    // Header format: "urn:schemas-upnp-org:service:ContentDirectory:1#Browse"
    size_t hash = header.find('#');
    if (hash != std::string::npos) {
        return header.substr(hash + 1, header.find_first_of("\" \t", hash) - hash - 1);
    }
    
    // Otherwise use the first element inside <s:Body>
    size_t pos = body.find("Body");
    if (pos == std::string::npos) return "";
    pos = body.find('<', pos);
    if (pos == std::string::npos) return "";
    size_t end = body.find_first_of(" \t\r\n/>", pos);
    if (end == std::string::npos) return "";
    std::string name = body.substr(pos + 1, end - pos - 1);
    size_t colon = name.find(':');
    return colon == std::string::npos ? name : name.substr(colon + 1);
}

std::string argument(const std::string& body, const std::string& name) {
    const std::string open = "<" + name;
    for (size_t pos = body.find(open); pos != std::string::npos; pos = body.find(open, pos + 1)) {
        size_t after = pos + open.length();
        if (after >= body.length()) return "";
        // Do not match <FilterFoo> when looking for <Filter>
        if (std::string("> \t\r\n/").find(body[after]) == std::string::npos) continue;
        
        size_t tag_end = body.find('>', after);
        if (tag_end == std::string::npos || body[tag_end - 1] == '/') return "";
        size_t close = body.find("</" + name, tag_end);
        if (close == std::string::npos) return "";
        return utils::unescapeXml(utils::trim(body.substr(tag_end + 1, close - tag_end - 1)));
    }
    return "";
}

Reply success(const std::string& service, const std::string& action, const std::string& arguments) {
    return {200, ENVELOPE_START + ("<u:" + action + "Response xmlns:u=\"urn:schemas-upnp-org:service:" + service +
                 ":1\">" + arguments + "</u:" + action + "Response>") + ENVELOPE_END};
}

Reply fault(int code, const std::string& description) {
    return {500, ENVELOPE_START +
                 ("<s:Fault><faultcode>s:Client</faultcode><faultstring>UPnPError</faultstring><detail>"
                  "<UPnPError xmlns=\"urn:schemas-upnp-org:control-1-0\"><errorCode>" + std::to_string(code) +
                  "</errorCode><errorDescription>" + utils::escapeXml(description) +
                  "</errorDescription></UPnPError></detail></s:Fault>") + ENVELOPE_END};
}

} // namespace soap
