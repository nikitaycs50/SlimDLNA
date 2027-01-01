#ifndef SOAP_H
#define SOAP_H

#include <string>

// Helpers shared by the two UPnP services
namespace soap {

// HTTP status and body for a SOAP reply
struct Reply {
    int status;
    std::string body;
};

// Get the action name ("Browse") from the SOAPACTION header, or from the
// request body when a device does not send the header
std::string actionName(const std::string& header, const std::string& body);

// Get the decoded text of an argument. Attributes on the tag are accepted:
// older devices send <ObjectID xmlns:dt="..." dt:dt="string">0</ObjectID>
std::string argument(const std::string& body, const std::string& name);

// Successful reply. `arguments` is XML that is already escaped
Reply success(const std::string& service, const std::string& action, const std::string& arguments);

// UPnP error reply (HTTP 500 with a SOAP fault, as the UPnP spec requires)
Reply fault(int code, const std::string& description);

} // namespace soap

#endif // SOAP_H
