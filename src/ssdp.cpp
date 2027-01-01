#include "ssdp.h"
#include "utils.h"
#include <iostream>
#include <sstream>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/time.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define SSDP_MULTICAST_ADDR "239.255.255.250"
#define SSDP_PORT 1900

SSDPResponder::SSDPResponder(const std::string& local_ip, int http_port, const std::string& uuid)
    : local_ip_(local_ip), http_port_(http_port), uuid_(uuid), running_(false), sock_(-1) {}

SSDPResponder::~SSDPResponder() {
    stop();
}

bool SSDPResponder::start() {
    if (running_) {
        return true;
    }
    
    // Create UDP socket
    sock_ = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock_ < 0) {
        utils::Log(std::cerr) << utils::colors::RED << "✗ Failed to create SSDP socket" << utils::colors::RESET << std::endl;
        return false;
    }
    
    // Allow multiple sockets to use the same PORT number
    int reuse = 1;
    if (setsockopt(sock_, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0) {
        utils::Log(std::cerr) << utils::colors::RED << "✗ Failed to set SO_REUSEADDR" << utils::colors::RESET << std::endl;
        close(sock_);
        sock_ = -1;
        return false;
    }
    
    #ifdef SO_REUSEPORT
    if (setsockopt(sock_, SOL_SOCKET, SO_REUSEPORT, &reuse, sizeof(reuse)) < 0) {
        utils::Log(std::cerr) << utils::colors::RED << "✗ Failed to set SO_REUSEPORT" << utils::colors::RESET << std::endl;
    }
    #endif
    
    // Bind to SSDP port
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(SSDP_PORT);
    
    if (bind(sock_, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        utils::Log(std::cerr) << utils::colors::RED << "✗ Failed to bind SSDP socket to port " << SSDP_PORT << utils::colors::RESET << std::endl;
        close(sock_);
        sock_ = -1;
        return false;
    }
    
    // Join multicast group
    // Name the interface explicitly: with INADDR_ANY the system may choose a VPN
    struct ip_mreq mreq;
    mreq.imr_multiaddr.s_addr = inet_addr(SSDP_MULTICAST_ADDR);
    mreq.imr_interface.s_addr = inet_addr(local_ip_.c_str());
    
    if (setsockopt(sock_, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof(mreq)) < 0) {
        utils::Log(std::cerr) << utils::colors::RED << "✗ Failed to join multicast group" << utils::colors::RESET << std::endl;
        close(sock_);
        sock_ = -1;
        return false;
    }
    
    unsigned char ttl = 4; // Recommended by UPnP
    setsockopt(sock_, IPPROTO_IP, IP_MULTICAST_IF, &mreq.imr_interface, sizeof(mreq.imr_interface));
    setsockopt(sock_, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof(ttl));
    fcntl(sock_, F_SETFD, FD_CLOEXEC);
    
    // Set socket timeout to allow checking running_ flag
    struct timeval tv = {1, 0};
    setsockopt(sock_, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    
    running_ = true;
    thread_ = std::thread(&SSDPResponder::run, this);
    notify_thread_ = std::thread(&SSDPResponder::notifyLoop, this);
    
    utils::Log() << utils::colors::GREEN << "✓ SSDP responder started on " << SSDP_MULTICAST_ADDR << ":" << SSDP_PORT << utils::colors::RESET << std::endl;
    
    return true;
}

void SSDPResponder::stop() {
    if (running_) {
        running_ = false;
        
        if (thread_.joinable()) {
            thread_.join();
        }
        
        if (notify_thread_.joinable()) {
            notify_thread_.join();
        }
        
        // Tell TVs that the server is gone, so it disappears from their lists
        sendNotify("ssdp:byebye");
        close(sock_);
        sock_ = -1;
        
        utils::Log() << utils::colors::GREY << "  SSDP responder stopped" << utils::colors::RESET << std::endl;
    }
}

bool SSDPResponder::isRunning() const {
    return running_;
}

std::vector<std::pair<std::string, std::string>> SSDPResponder::targets() const {
    std::string device = "uuid:" + uuid_;
    std::vector<std::pair<std::string, std::string>> result = {{device, device}};
    for (const char* target : {"upnp:rootdevice",
                               "urn:schemas-upnp-org:device:MediaServer:1",
                               "urn:schemas-upnp-org:service:ContentDirectory:1",
                               "urn:schemas-upnp-org:service:ConnectionManager:1"}) {
        result.push_back({target, device + "::" + target});
    }
    return result;
}

void SSDPResponder::run() {
    char buffer[4096];
    
    while (running_) {
        struct sockaddr_in from_addr;
        socklen_t from_len = sizeof(from_addr);
        
        ssize_t len = recvfrom(sock_, buffer, sizeof(buffer), 0,
                              (struct sockaddr*)&from_addr, &from_len);
        
        if (len > 0) {
            std::string message(buffer, len);
            if (message.compare(0, 8, "M-SEARCH") == 0) {
                handleMSearch(message, from_addr);
            }
        } else if (len < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
            usleep(200000); // Do not spin if the network goes down
        }
    }
}

// Get a header from an SSDP message. Compares complete header names: a search
// for "ST:" alone would also find the end of "HOST:"
static std::string findHeader(const std::string& message, const std::string& name) {
    std::istringstream lines(message);
    std::string line;
    while (std::getline(lines, line)) {
        size_t colon = line.find(':');
        if (colon != std::string::npos && utils::toLower(utils::trim(line.substr(0, colon))) == name) {
            return utils::trim(line.substr(colon + 1));
        }
    }
    return "";
}

void SSDPResponder::handleMSearch(const std::string& message, const struct sockaddr_in& from_addr) {
    std::string st = findHeader(message, "st");
    
    if (utils::verboseLevel >= 2) {
        char from_ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &from_addr.sin_addr, from_ip, INET_ADDRSTRLEN);
        utils::Log() << utils::colors::GREY << "  📡 M-SEARCH from " << from_ip << " (" << st << ")" << utils::colors::RESET << std::endl;
        if (utils::verboseLevel >= 3) {
            utils::Log() << utils::colors::GREY << message << utils::colors::RESET << std::endl;
        }
    }
    
    // "ssdp:all" gets one response for each target
    for (const auto& target : targets()) {
        if (st == "ssdp:all" || st == target.first) {
            sendResponse(target.first, target.second, from_addr);
        }
    }
}

void SSDPResponder::sendResponse(const std::string& st, const std::string& usn, const struct sockaddr_in& to_addr) {
    // Use the address on the same network as the device that is asking
    std::string location = "http://" + utils::getLocalIPFor(to_addr, local_ip_) + ":" + std::to_string(http_port_) + "/description.xml";
    
    std::ostringstream response;
    response << "HTTP/1.1 200 OK\r\n"
             << "CACHE-CONTROL: max-age=1800\r\n"
             << "DATE: " << utils::getHttpDate() << "\r\n"
             << "EXT:\r\n"
             << "LOCATION: " << location << "\r\n"
             << "SERVER: " << utils::getServerString() << "\r\n"
             << "ST: " << st << "\r\n"
             << "USN: " << usn << "\r\n"
             << "CONTENT-LENGTH: 0\r\n"
             << "\r\n";
    
    std::string response_str = response.str();
    sendto(sock_, response_str.c_str(), response_str.length(), 0,
           (const struct sockaddr*)&to_addr, sizeof(to_addr));
    
    if (utils::verboseLevel >= 3) {
        utils::Log() << utils::colors::BLUE << "  📤 SSDP response:" << utils::colors::RESET << std::endl;
        utils::Log() << utils::colors::GREY << response_str << utils::colors::RESET << std::endl;
    }
}

void SSDPResponder::notifyLoop() {
    // Clear what TVs may remember from a run that ended without a goodbye, then
    // announce twice because UDP packets can get lost
    sendNotify("ssdp:byebye");
    usleep(200000);
    sendNotify("ssdp:alive");
    
    // Repeat after 1 second and then every 30 seconds.
    // Use short sleeps to allow quick shutdown
    int seconds = 0;
    while (running_) {
        sleep(1);
        if (running_ && seconds++ % 30 == 0) {
            sendNotify("ssdp:alive");
        }
    }
}

void SSDPResponder::sendNotify(const std::string& type) {
    std::string location = "http://" + local_ip_ + ":" + std::to_string(http_port_) + "/description.xml";
    
    struct sockaddr_in notify_addr;
    memset(&notify_addr, 0, sizeof(notify_addr));
    notify_addr.sin_family = AF_INET;
    notify_addr.sin_addr.s_addr = inet_addr(SSDP_MULTICAST_ADDR);
    notify_addr.sin_port = htons(SSDP_PORT);
    
    for (const auto& target : targets()) {
        std::ostringstream notify;
        notify << "NOTIFY * HTTP/1.1\r\n"
               << "HOST: " << SSDP_MULTICAST_ADDR << ":" << SSDP_PORT << "\r\n";
        if (type == "ssdp:alive") {
            notify << "CACHE-CONTROL: max-age=1800\r\n"
                   << "LOCATION: " << location << "\r\n"
                   << "SERVER: " << utils::getServerString() << "\r\n";
        }
        notify << "NT: " << target.first << "\r\n"
               << "NTS: " << type << "\r\n"
               << "USN: " << target.second << "\r\n"
               << "\r\n";
        
        std::string notify_str = notify.str();
        sendto(sock_, notify_str.c_str(), notify_str.length(), 0,
               (struct sockaddr*)&notify_addr, sizeof(notify_addr));
        
        if (utils::verboseLevel >= 3) {
            utils::Log() << utils::colors::GREY << notify_str << utils::colors::RESET << std::endl;
        }
    }
    
    if (utils::verboseLevel >= 2) {
        utils::Log() << utils::colors::GREY << "  📢 NOTIFY " << type << utils::colors::RESET << std::endl;
    }
}
