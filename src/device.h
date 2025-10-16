#ifndef DEVICE_H
#define DEVICE_H

#include <string>

namespace device {

// Generate device description XML
std::string generateDeviceDescription(const std::string& local_ip, int port, const std::string& uuid, const std::string& friendly_name = "SlimDLNA");

// Generate ContentDirectory service description XML
std::string generateContentDirectoryDescription();

// Generate ConnectionManager service description XML
std::string generateConnectionManagerDescription();

} // namespace device

#endif // DEVICE_H

