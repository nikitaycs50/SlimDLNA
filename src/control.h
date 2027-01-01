#ifndef CONTROL_H
#define CONTROL_H

#include "server_state.h"
#include "thumbnails.h"
#include <ctime>
#include <functional>
#include <string>

// What the control panels (terminal and web) show and can do. Both use the
// same functions, so they always have the same effect
struct Control {
    ServerState& state;
    Thumbnails* thumbnails;              // May be nullptr
    std::string name;
    std::string address;                 // "http://192.168.1.2:8200"
    std::string path;                    // Scanned folder
    std::string web_address;             // "http://192.168.1.2:58085", "" without web interface
    std::string pin;                     // For changes in the web interface from other devices
    bool can_convert;                    // Is ffmpeg installed?
    time_t started;
    std::function<void()> rescan;        // Starts a rescan in the background
    std::function<bool()> is_scanning;
    std::function<void()> on_change;     // Settings that affect the TV have changed
    std::function<void()> quit;
    
    void changeOptions(const std::function<void(DeliveryOptions&)>& change) const {
        state.changeOptions(change);
        on_change();
    }
};

#endif // CONTROL_H
