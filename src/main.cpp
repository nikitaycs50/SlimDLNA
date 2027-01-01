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
#include "web_server.h"
#include <atomic>
#include <csignal>
#include <iostream>
#include <memory>
#include <mutex>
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
    std::mutex scan_mutex; // Both control panels can start a rescan
    std::atomic<bool> scanning(false);
    auto rescan = [&] {
        std::lock_guard<std::mutex> lock(scan_mutex);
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
    
    Control control = {state, thumbnails.get(), settings.name, address, path, "", "", can_convert, time(nullptr), rescan,
                       [&] { return scanning.load(); }, [&] { server.notifyUpdate(); }, [] { g_running = false; }};
    
    // Control panel in the browser. TVs do not need it, so the server also runs without
    std::unique_ptr<WebServer> web;
    if (settings.web_port > 0) {
        control.web_address = "http://" + local_ip + ":" + std::to_string(settings.web_port);
        control.pin = WebServer::createPin();
        web.reset(new WebServer(settings.web_port, control));
        if (web->start()) {
            logLine(utils::colors::GREEN, "✓ Web interface at " + control.web_address);
        } else {
            logLine(utils::colors::YELLOW, "⚠ No web interface: port " + std::to_string(settings.web_port) +
                                           " is in use. Choose another one with --web");
            web.reset();
            control.web_address.clear();
        }
    }
    
    // Control panel in the terminal
    if (settings.interface && Tui::isPossible()) {
        Tui(control).run(g_running);
        g_running = false;
    } else {
        // Not through the log, which everybody in the network can read in the web interface
        if (web) std::cout << "  PIN for changes from other devices: " << control.pin << std::endl;
        logLine(utils::colors::GREY, "  Press Ctrl+C to stop.");
        while (g_running) usleep(250000);
    }
    
    utils::Log() << std::endl << utils::colors::YELLOW << "Stopping..." << utils::colors::RESET << std::endl;
    if (web) web->stop(); // First, because it can start a rescan
    if (scan_thread.joinable()) scan_thread.join();
    ssdp.stop();
    if (thumbnails) thumbnails->stop();
    server.stop();
    logLine(utils::colors::GREEN, "✓ Server stopped. Goodbye!");
    return 0;
}
