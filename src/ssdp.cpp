#include "ssdp.h"
#include "utils.h"
#include <iostream>
#include <sstream>
#include <cstring>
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
        std::cerr << utils::colors::RED << "✗ Failed to create SSDP socket" << utils::colors::RESET << std::endl;
        return false;
    }
    
    // Allow multiple sockets to use the same PORT number
    int reuse = 1;
    if (setsockopt(sock_, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0) {
        std::cerr << utils::colors::RED << "✗ Failed to set SO_REUSEADDR" << utils::colors::RESET << std::endl;
        close(sock_);
        return false;
    }
    
    #ifdef SO_REUSEPORT
    if (setsockopt(sock_, SOL_SOCKET, SO_REUSEPORT, &reuse, sizeof(reuse)) < 0) {
        std::cerr << utils::colors::RED << "✗ Failed to set SO_REUSEPORT" << utils::colors::RESET << std::endl;
    }
    #endif
    
    // Bind to SSDP port
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(SSDP_PORT);
    
    if (bind(sock_, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        std::cerr << utils::colors::RED << "✗ Failed to bind SSDP socket to port " << SSDP_PORT << utils::colors::RESET << std::endl;
        close(sock_);
        return false;
    }
    
    // Join multicast group
    struct ip_mreq mreq;
    mreq.imr_multiaddr.s_addr = inet_addr(SSDP_MULTICAST_ADDR);
    mreq.imr_interface.s_addr = INADDR_ANY;
    
    if (setsockopt(sock_, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof(mreq)) < 0) {
        std::cerr << utils::colors::RED << "✗ Failed to join multicast group" << utils::colors::RESET << std::endl;
        close(sock_);
        return false;
    }
    
    running_ = true;
    thread_ = std::thread(&SSDPResponder::run, this);
    notify_thread_ = std::thread(&SSDPResponder::notifyLoop, this);
    
    std::cout << utils::colors::GREEN << "✓ SSDP responder started on " << SSDP_MULTICAST_ADDR << ":" << SSDP_PORT << utils::colors::RESET << std::endl;
    
    // Send initial NOTIFY announcement
    sendNotify();
    
    return true;
}

void SSDPResponder::stop() {
    if (running_) {
        running_ = false;
        
        if (sock_ >= 0) {
            close(sock_);
            sock_ = -1;
        }
        
        if (thread_.joinable()) {
            thread_.join();
        }
        
        if (notify_thread_.joinable()) {
            notify_thread_.join();
        }
        
        std::cout << utils::colors::GREY << "  SSDP responder stopped" << utils::colors::RESET << std::endl;
    }
}

bool SSDPResponder::isRunning() const {
    return running_;
}

void SSDPResponder::run() {
    char buffer[4096];
    
    while (running_) {
        struct sockaddr_in from_addr;
        socklen_t from_len = sizeof(from_addr);
        
        // Set socket timeout to allow checking running_ flag
        struct timeval tv;
        tv.tv_sec = 1;
        tv.tv_usec = 0;
        setsockopt(sock_, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        
        ssize_t len = recvfrom(sock_, buffer, sizeof(buffer) - 1, 0,
                              (struct sockaddr*)&from_addr, &from_len);
        
        if (len > 0) {
            buffer[len] = '\0';
            std::string message(buffer);
            
            // Check if it's an M-SEARCH request
            if (message.find("M-SEARCH") != std::string::npos) {
                handleMSearch(message, from_addr);
            }
        }
    }
}

void SSDPResponder::handleMSearch(const std::string& message, struct sockaddr_in& from_addr) {
    char from_ip[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &from_addr.sin_addr, from_ip, INET_ADDRSTRLEN);
    
    // Verbose: Print full M-SEARCH message (only at max verbosity)
    if (utils::verboseLevel >= 3) {
        std::cout << utils::colors::BLUE << "  📥 Full M-SEARCH from " << from_ip << ":" << utils::colors::RESET << std::endl;
        std::cout << utils::colors::GREY << message << utils::colors::RESET << std::endl;
    }
    
    // Parse ST (Search Target) header - look for "ST: " (with space after colon)
    std::string st;
    size_t st_pos = message.find("ST: ");
    if (st_pos == std::string::npos) {
        st_pos = message.find("st: ");
    }
    if (st_pos == std::string::npos) {
        st_pos = message.find("ST:");
        if (st_pos != std::string::npos) st_pos += 3;
    } else {
        st_pos += 4; // Skip "ST: "
    }
    
    if (st_pos != std::string::npos && st_pos < message.length()) {
        size_t end = message.find_first_of("\r\n", st_pos);
        if (end != std::string::npos) {
            st = message.substr(st_pos, end - st_pos);
            // Trim whitespace
            size_t first = st.find_first_not_of(" \t");
            size_t last = st.find_last_not_of(" \t");
            if (first != std::string::npos && last != std::string::npos) {
                st = st.substr(first, last - first + 1);
            }
        }
    }
    
    if (st.empty()) {
        st = "unknown";
    }
    
    if (utils::verboseLevel >= 2) {
        std::cout << utils::colors::GREY << "  📡 M-SEARCH from " << from_ip << " (" << st << ")" << utils::colors::RESET << std::endl;
    }
    
    // Respond to relevant search targets
    if (st == "ssdp:all" || st == "upnp:rootdevice" || 
        st == "urn:schemas-upnp-org:device:MediaServer:1" ||
        st == "urn:schemas-upnp-org:service:ContentDirectory:1" ||
        st == "urn:schemas-upnp-org:service:ConnectionManager:1") {
        sendResponse(st, from_addr);
    }
}

void SSDPResponder::sendResponse(const std::string& st, struct sockaddr_in& to_addr) {
    std::string location = "http://" + local_ip_ + ":" + std::to_string(http_port_) + "/description.xml";
    
    // Build SSDP response with consistent UUID
    std::ostringstream response;
    response << "HTTP/1.1 200 OK\r\n"
             << "CACHE-CONTROL: max-age=1800\r\n"
             << "EXT:\r\n"
             << "LOCATION: " << location << "\r\n"
             << "SERVER: macOS/24.6.0 UPnP/1.0 DLNADOC/1.50 SlimDLNA/1.0\r\n"
             << "ST: " << st << "\r\n"
             << "USN: uuid:" << uuid_ << "::" << st << "\r\n"
             << "DATE: " << utils::getHttpDate() << "\r\n"
             << "\r\n";
    
    std::string response_str = response.str();
    
    // Send response
    sendto(sock_, response_str.c_str(), response_str.length(), 0,
           (struct sockaddr*)&to_addr, sizeof(to_addr));
    
    if (utils::verboseLevel >= 2) {
        char to_ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &to_addr.sin_addr, to_ip, INET_ADDRSTRLEN);
        std::cout << utils::colors::GREY << "  📤 SSDP response to " << to_ip << utils::colors::RESET << std::endl;
    }
    
    // Verbose: Print full SSDP response
    if (utils::verboseLevel >= 3) {
        std::cout << utils::colors::BLUE << "  📤 Full SSDP Response:" << utils::colors::RESET << std::endl;
        std::cout << utils::colors::GREY << response_str << utils::colors::RESET << std::endl;
    }
}

void SSDPResponder::notifyLoop() {
    // Send periodic NOTIFY announcements every 30 seconds
    // Use short sleeps to allow quick shutdown
    int sleep_counter = 0;
    while (running_) {
        sleep(1);  // Sleep 1 second at a time
        sleep_counter++;
        
        if (sleep_counter >= 30) {
            if (running_) {
                sendNotify();
            }
            sleep_counter = 0;
        }
    }
}

void SSDPResponder::sendNotify() {
    if (sock_ < 0) return;
    
    std::string location = "http://" + local_ip_ + ":" + std::to_string(http_port_) + "/description.xml";
    
    // Device types to announce
    std::vector<std::string> notify_types = {
        "upnp:rootdevice",
        "uuid:" + uuid_,
        "urn:schemas-upnp-org:device:MediaServer:1",
        "urn:schemas-upnp-org:service:ContentDirectory:1",
        "urn:schemas-upnp-org:service:ConnectionManager:1"
    };
    
    struct sockaddr_in notify_addr;
    memset(&notify_addr, 0, sizeof(notify_addr));
    notify_addr.sin_family = AF_INET;
    notify_addr.sin_addr.s_addr = inet_addr(SSDP_MULTICAST_ADDR);
    notify_addr.sin_port = htons(SSDP_PORT);
    
    for (const auto& nt : notify_types) {
        std::ostringstream notify;
        notify << "NOTIFY * HTTP/1.1\r\n"
               << "HOST: " << SSDP_MULTICAST_ADDR << ":" << SSDP_PORT << "\r\n"
               << "CACHE-CONTROL: max-age=1800\r\n"
               << "LOCATION: " << location << "\r\n"
               << "NT: " << nt << "\r\n"
               << "NTS: ssdp:alive\r\n"
               << "SERVER: macOS/24.6.0 UPnP/1.0 DLNADOC/1.50 SlimDLNA/1.0\r\n"
               << "USN: uuid:" << uuid_ << "::" << nt << "\r\n"
               << "\r\n";
        
        std::string notify_str = notify.str();
        sendto(sock_, notify_str.c_str(), notify_str.length(), 0,
               (struct sockaddr*)&notify_addr, sizeof(notify_addr));
        
        if (utils::verboseLevel >= 2) {
            std::cout << utils::colors::GREY << "  📢 NOTIFY: " << nt << utils::colors::RESET << std::endl;
        }
        
        if (utils::verboseLevel >= 3) {
            std::cout << utils::colors::BLUE << "  📢 Full NOTIFY:" << utils::colors::RESET << std::endl;
            std::cout << utils::colors::GREY << notify_str << utils::colors::RESET << std::endl;
        }
    }
}

