#include "cli.h"
#include "ffmpeg_process.h"
#include "http_server.h"
#include "scanner.h"
#include "server_state.h"
#include "ssdp.h"
#include "thumbnails.h"
#include "tui.h"
#include "utils.h"
#include "version.h"
#include <atomic>
#include <csignal>
#include <iostream>
#include <memory>
#include <thread>
#include <unistd.h>

// Cleared by signals and by the control panel to end the program
static std::atomic<bool> g_running(true);

// Signal handler for graceful shutdown. Must not print: that can deadlock when
// the signal arrives while something else is being printed
static void signalHandler(int) {
    g_running = false;
}

static void logLine(const char* color, const std::string& text) {
    utils::Log() << color << text << utils::colors::RESET << std::endl;
}

int main(int argc, char* argv[]) {
    Settings settings;
    switch (cli::parse(argc, argv, settings)) {
        case cli::Result::Exit: return 0;
        case cli::Result::Error: return 1;
        case cli::Result::Run: break;
    }
    
    signal(SIGINT, signalHandler);
    signal(SIGTERM, signalHandler);
    signal(SIGHUP, signalHandler);  // The terminal window was closed
    signal(SIGPIPE, SIG_IGN);       // A device closing its connection must not end the server
    
    utils::Log() << std::endl << "  " << utils::colors::BOLD << utils::colors::CYAN << "▶ SlimDLNA " << APP_VERSION
                 << utils::colors::RESET << utils::colors::GREY << "  build " << APP_BUILD_NUMBER << ", by NikitaY.com"
                 << utils::colors::RESET << std::endl << std::endl;
    
    bool can_convert = FFmpegProcess::isAvailable();
    if (!can_convert) {
        logLine(utils::colors::YELLOW, "⚠ ffmpeg was not found: no previews, and no converting for older TVs.\n"
                                       "  Install it with: brew install ffmpeg");
        settings.delivery.transcode = TranscodeMode::Never;
        settings.thumbnails = false;
    }
    
    // Scan for video files
    std::string path = utils::expandPath(settings.path);
    VideoScanner scanner;
    MediaLibrary library = scanner.scan(path, settings.max_videos, g_running);
    if (!g_running) return 0;
    if (library.size() == 0) {
        utils::Log(std::cerr) << utils::colors::RED << "✗ No videos found in " << path << utils::colors::RESET << std::endl
                              << "  Choose another folder: slimdlna /path/to/videos" << std::endl;
        return 1;
    }
    logLine(utils::colors::GREEN, "✓ " + std::to_string(library.size()) + " videos");
    
    // Create previews in the background
    std::unique_ptr<Thumbnails> thumbnails;
    if (settings.thumbnails) {
        thumbnails.reset(new Thumbnails());
        if (thumbnails->start()) {
            thumbnails->setVideos(library);
        } else {
            thumbnails.reset();
        }
    }
    
    // Start the server and announce it on the network
    ServerState state(std::move(library), settings.delivery, thumbnails != nullptr);
    HTTPServer server(settings.port, state, thumbnails.get(), settings.name);
    if (!server.start()) return 1;
    
    std::string local_ip = utils::getLocalIP();
    SSDPResponder ssdp(local_ip, settings.port, server.getUUID());
    if (!ssdp.start()) return 1;
    
    std::string address = "http://" + local_ip + ":" + std::to_string(settings.port);
    utils::Log() << std::endl << utils::colors::BOLD << utils::colors::GREEN << "✓ Running at " << address
                 << utils::colors::RESET << std::endl
                 << "  Choose \"" << settings.name << "\" in the media player or source list of your TV." << std::endl;
    
    // Rescan in the background, so that TVs can keep playing
    std::thread scan_thread;
    std::atomic<bool> scanning(false);
    auto rescan = [&] {
        if (scanning.exchange(true)) return;
        if (scan_thread.joinable()) scan_thread.join();
        scan_thread = std::thread([&] {
            MediaLibrary updated = scanner.scan(path, settings.max_videos, g_running);
            if (g_running) {
                logLine(utils::colors::GREEN, "✓ " + std::to_string(updated.size()) + " videos after rescan");
                if (thumbnails) thumbnails->setVideos(updated);
                state.setLibrary(std::move(updated));
                server.notifyUpdate();
            }
            scanning = false;
        });
    };
    
    if (settings.interface && Tui::isPossible()) {
        Tui::Info info = {settings.name, address, path, can_convert, rescan, [&] { return scanning.load(); },
                          [&] { server.notifyUpdate(); }};
        Tui(state, thumbnails.get(), info).run(g_running);
        g_running = false;
    } else {
        logLine(utils::colors::GREY, "  Press Ctrl+C to stop.");
        while (g_running) sleep(1);
    }
    
    utils::Log() << std::endl << utils::colors::YELLOW << "Stopping..." << utils::colors::RESET << std::endl;
    if (scan_thread.joinable()) scan_thread.join();
    ssdp.stop();
    if (thumbnails) thumbnails->stop();
    server.stop();
    logLine(utils::colors::GREEN, "✓ Server stopped. Goodbye!");
    return 0;
}
