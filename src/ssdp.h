#ifndef SSDP_H
#define SSDP_H

#include <string>
#include <atomic>
#include <thread>

// SSDP (Simple Service Discovery Protocol) handler for UPnP device discovery
class SSDPResponder {
public:
    SSDPResponder(const std::string& local_ip, int http_port, const std::string& uuid);
    ~SSDPResponder();
    
    // Start SSDP responder thread
    bool start();
    
    // Stop SSDP responder
    void stop();
    
    // Check if running
    bool isRunning() const;
    
private:
    std::string local_ip_;
    int http_port_;
    std::string uuid_;
    std::atomic<bool> running_;
    std::thread thread_;
    std::thread notify_thread_;
    int sock_;
    
    // Main responder loop
    void run();
    
    // Periodic NOTIFY announcement loop
    void notifyLoop();
    
    // Send NOTIFY announcement
    void sendNotify();
    
    // Handle M-SEARCH request
    void handleMSearch(const std::string& message, struct sockaddr_in& from_addr);
    
    // Send SSDP response
    void sendResponse(const std::string& st, struct sockaddr_in& to_addr);
};

#endif // SSDP_H

