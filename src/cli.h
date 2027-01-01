#ifndef CLI_H
#define CLI_H

#include "delivery.h"
#include <string>

// Settings from the command line
struct Settings {
    std::string path = "~/Movies/";
    std::string name = "SlimDLNA";
    int port = 8200;
    int web_port = 58085; // 0: no web interface
    size_t max_videos = 100;
    bool thumbnails = true;
    bool interface = true;
    DeliveryOptions delivery;
};

namespace cli {

enum class Result { Run, Exit, Error };

// Read the command line. Prints help, information and error messages itself
Result parse(int argc, char* argv[], Settings& settings);

} // namespace cli

#endif // CLI_H
