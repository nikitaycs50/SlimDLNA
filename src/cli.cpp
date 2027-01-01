#include "cli.h"
#include "ffmpeg_process.h"
#include "utils.h"
#include "version.h"
#include <cstdio>
#include <cstdlib>
#include <iostream>

namespace cli {

namespace {

// Colors for one output stream, empty when it is not a terminal
struct Style {
    const char *reset = "", *bold = "", *title = "", *option = "", *value = "", *dim = "", *good = "", *bad = "";
    
    explicit Style(FILE* stream) {
        if (!utils::supportsColor(stream)) return;
        reset = utils::colors::RESET;
        bold = utils::colors::BOLD;
        title = "\033[1;96m";
        option = utils::colors::GREEN;
        value = utils::colors::YELLOW;
        dim = utils::colors::GREY;
        good = utils::colors::GREEN;
        bad = utils::colors::RED;
    }
};

void printTitle(const Style& s) {
    std::cout << "\n  " << s.title << "▶ SlimDLNA " << APP_VERSION << s.reset << s.dim
              << "  Stream your videos to any TV, even an old one" << s.reset << "\n";
}

void printOption(const Style& s, const char* names, const char* value, const char* text, const char* note = "") {
    int width = 25 - static_cast<int>(std::string(names).size() + std::string(value).size());
    std::cout << "    " << s.option << names << s.reset << (*value ? " " : "") << s.value << value << s.reset
              << std::string(width > 0 ? width : 1, ' ') << (*value ? "" : " ") << text;
    if (*note) std::cout << s.dim << "  " << note << s.reset;
    std::cout << "\n";
}

void printExample(const Style& s, const char* arguments, const char* text) {
    std::string padding(arguments[0] ? 28 - std::string(arguments).size() : 28, ' ');
    std::cout << "    " << s.dim << "$ " << s.reset << s.bold << "slimdlna " << s.reset << arguments << padding << s.dim
              << text << s.reset << "\n";
}

void printHelp() {
    Style s(stdout);
    auto heading = [&s](const char* text) { std::cout << "\n  " << s.title << text << s.reset << "\n"; };
    
    printTitle(s);
    heading("USAGE");
    std::cout << "    " << s.bold << "slimdlna " << s.reset << s.option << "[options] " << s.value << "[folder]" << s.reset
              << s.dim << "        folder: where your videos are (default: ~/Movies)" << s.reset << "\n";
    
    heading("SERVER");
    printOption(s, "-n, --name", "NAME", "Name shown on the TV", "default: SlimDLNA");
    printOption(s, "-p, --port", "PORT", "Port for TVs", "default: 8200");
    printOption(s, "-m, --max", "COUNT", "Serve the COUNT newest videos", "default: 100");
    
    heading("WHAT THE TV SHOWS");
    printOption(s, "-f, --flat", "", "One list, newest first, instead of your folders");
    printOption(s, "--no-thumbnails", "", "No preview pictures");
    
    heading("VIDEO");
    std::cout << s.dim << "    By default, only videos that an older TV cannot play are converted.\n" << s.reset;
    printOption(s, "-t, --transcode", "", "Convert every video", "if a TV rejects originals");
    printOption(s, "-nt, --notranscode", "", "Never convert", "for modern devices");
    printOption(s, "-s, --simple", "", "Leave out DLNA profiles", "for very old or picky TVs");
    
    heading("WEB INTERFACE");
    printOption(s, "-w, --web", "PORT", "Port for your browser", "default: 58085");
    printOption(s, "--no-web", "", "No web interface");
    
    heading("SCREEN");
    printOption(s, "-v, -vv, -vvv", "", "Log requests, details, everything");
    printOption(s, "--plain", "", "Print a simple log instead of the control panel");
    printOption(s, "-a, --about", "", "Version and system information");
    printOption(s, "-h, --help", "", "This help");
    
    heading("EXAMPLES");
    printExample(s, "", "Serve ~/Movies");
    printExample(s, "~/Videos", "Serve another folder");
    printExample(s, "-n \"Living Room\" ~/Videos", "With its own name");
    printExample(s, "-s -t ~/Videos", "Maximum compatibility");
    
    heading("WHILE IT RUNS");
    std::cout << "    The control panel shows what is playing, your videos and the log.\n"
              << "    Press " << s.option << "v" << s.reset << " log level, " << s.option << "t" << s.reset << " converting, "
              << s.option << "f" << s.reset << " folders, " << s.option << "r" << s.reset << " rescan, "
              << s.option << "q" << s.reset << " quit.\n"
              << "    The same controls are in your browser: " << s.value << "http://localhost:58085" << s.reset << "\n\n";
}

void printAbout() {
    Style s(stdout);
    auto row = [&s](const char* label, const std::string& text) {
        std::cout << "    " << s.dim << label << std::string(12 - std::string(label).size(), ' ') << s.reset << text << "\n";
    };
    printTitle(s);
    std::cout << "\n";
    row("Version", std::string(APP_VERSION) + " (build " + std::to_string(APP_BUILD_NUMBER) + ", " + APP_BUILD_DATE + ")");
    row("Website", "https://slimdlna.com");
    row("Source", "https://github.com/nikitaycs50/SlimDLNA");
    row("Address", utils::getLocalIP());
    row("Converting", FFmpegProcess::isAvailable()
        ? std::string(s.good) + "available" + s.reset + " (ffmpeg found)"
        : std::string(s.bad) + "not available" + s.reset + ", install it with: brew install ffmpeg");
    std::cout << "\n    " << s.dim << "© 2025-2027 NikitaY.com" << s.reset << "\n\n";
}

Result error(const std::string& message) {
    Style s(stderr);
    std::cerr << "\n  " << s.bad << "✗ " << message << s.reset << "\n"
              << "    See all options with " << s.option << "slimdlna --help" << s.reset << "\n\n";
    return Result::Error;
}

} // namespace

Result parse(int argc, char* argv[], Settings& settings) {
    bool has_path = false;
    
    for (int i = 1; i < argc; i++) {
        std::string arg(argv[i]);
        bool has_value = arg == "-n" || arg == "--name" || arg == "-p" || arg == "--port" || arg == "-m" || arg == "--max" ||
                         arg == "-w" || arg == "--web";
        std::string value;
        uint64_t number = 0;
        if (has_value) {
            if (i + 1 >= argc) return error(arg + " needs a value");
            value = argv[++i];
        }
        
        if (arg == "-h" || arg == "--help") {
            printHelp();
            return Result::Exit;
        } else if (arg == "-a" || arg == "--about" || arg == "--version") {
            printAbout();
            return Result::Exit;
        } else if (arg == "-v") {
            utils::verboseLevel = 1;
        } else if (arg == "-vv") {
            utils::verboseLevel = 2;
        } else if (arg == "-vvv") {
            utils::verboseLevel = 3;
        } else if (arg == "-n" || arg == "--name") {
            settings.name = value;
        } else if (arg == "-p" || arg == "--port" || arg == "-w" || arg == "--web") {
            if (!utils::parseUInt(value, number) || number == 0 || number > 65535) {
                return error("\"" + value + "\" is not a port. Use a number from 1 to 65535");
            }
            (arg == "-p" || arg == "--port" ? settings.port : settings.web_port) = static_cast<int>(number);
        } else if (arg == "-m" || arg == "--max") {
            if (!utils::parseUInt(value, number) || number == 0) {
                return error("\"" + value + "\" is not a number of videos");
            }
            settings.max_videos = number;
        } else if (arg == "-t" || arg == "--transcode") {
            settings.delivery.transcode = TranscodeMode::Always;
        } else if (arg == "-nt" || arg == "--notranscode") {
            settings.delivery.transcode = TranscodeMode::Never;
        } else if (arg == "-s" || arg == "--simple") {
            settings.delivery.simple_mode = true;
        } else if (arg == "-f" || arg == "--flat") {
            settings.delivery.folders = false;
        } else if (arg == "--no-thumbnails") {
            settings.thumbnails = false;
        } else if (arg == "--no-web") {
            settings.web_port = 0;
        } else if (arg == "--plain") {
            settings.interface = false;
        } else if (!arg.empty() && arg[0] != '-') {
            if (has_path) return error("Only one folder is possible. Put names with spaces in quotes");
            settings.path = arg;
            has_path = true;
        } else {
            return error("Unknown option: " + arg);
        }
    }
    if (settings.port == settings.web_port) return error("TVs and the web interface need different ports");
    return Result::Run;
}

} // namespace cli
