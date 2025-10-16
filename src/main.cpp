#include "version.h"
#include "utils.h"
#include "scanner.h"
#include "media.h"
#include "http_server.h"
#include "ssdp.h"
#include "content_directory.h"
#include <iostream>
#include <csignal>
#include <atomic>
#include <unistd.h>

// Global flag for signal handling
std::atomic<bool> g_running(true);

// Signal handler for graceful shutdown
void signalHandler(int signal) {
    std::cout << utils::colors::YELLOW << "\n⚠ Received signal " << signal << ", shutting down..." << utils::colors::RESET << std::endl;
    g_running = false;
}

void printUsage(const char* program) {
    std::cout << "Usage: " << program << " [OPTIONS] [path]" << std::endl;
    std::cout << std::endl;
    std::cout << "Options:" << std::endl;
    std::cout << "  -v, -vv, -vvv    Verbose logging (more v's = more verbose)" << std::endl;
    std::cout << "  -n, --name NAME  Server name (default: SlimDLNA)" << std::endl;
    std::cout << "  -h, --help       Show this help message" << std::endl;
    std::cout << std::endl;
    std::cout << "Arguments:" << std::endl;
    std::cout << "  path             Directory to scan for video files (default: ~/Movies/)" << std::endl;
    std::cout << std::endl;
    std::cout << "Examples:" << std::endl;
    std::cout << "  " << program << std::endl;
    std::cout << "  " << program << " -vvv" << std::endl;
    std::cout << "  " << program << " --name \"My Videos\" ~/Videos" << std::endl;
    std::cout << "  " << program << " -vv -n MediaCenter /path/to/videos" << std::endl;
}

int main(int argc, char* argv[]) {
    std::cout << utils::colors::BOLD << utils::colors::CYAN;
    std::cout << "========================================" << std::endl;
    std::cout << "  SlimDLNA Media Server v" << APP_VERSION << std::endl;
    std::cout << "  Build " << APP_BUILD_NUMBER << " | " << APP_BUILD_DATE << std::endl;
    std::cout << "        by NikitaY.com" << std::endl;
    std::cout << "========================================" << utils::colors::RESET << std::endl;
    std::cout << std::endl;
    
    // Parse command line arguments
    std::string scan_path = "~/Movies/";
    std::string server_name = "SlimDLNA";
    
    for (int i = 1; i < argc; i++) {
        std::string arg(argv[i]);
        
        if (arg == "-h" || arg == "--help") {
            printUsage(argv[0]);
            return 0;
        } else if (arg == "-v") {
            utils::verboseLevel = 1;
        } else if (arg == "-vv") {
            utils::verboseLevel = 2;
        } else if (arg == "-vvv") {
            utils::verboseLevel = 3;
        } else if (arg == "-n" || arg == "--name") {
            if (i + 1 < argc) {
                server_name = argv[++i];
            }
        } else if (arg[0] != '-') {
            // It's a path
            scan_path = arg;
        }
    }
    
    if (utils::verboseLevel > 0) {
        std::cout << utils::colors::BLUE << "🔍 Verbose logging level: " << utils::verboseLevel << utils::colors::RESET << std::endl;
        std::cout << std::endl;
    }
    
    // Show server name
    std::cout << utils::colors::CYAN << "📡 Server name: " << utils::colors::WHITE << server_name << utils::colors::RESET << std::endl;
    
    // Expand path (handle ~/)
    scan_path = utils::expandPath(scan_path);
    
    // Setup signal handlers for graceful shutdown
    signal(SIGINT, signalHandler);
    signal(SIGTERM, signalHandler);
    
    std::cout << utils::colors::YELLOW << "Scan directory: " << utils::colors::WHITE << scan_path << utils::colors::RESET << std::endl;
    std::cout << std::endl;
    
    // Step 1: Scan for video files
    std::cout << utils::colors::CYAN << "Step 1: " << utils::colors::RESET << "Scanning for video files..." << std::endl;
    VideoScanner scanner;
    MediaLibrary library = scanner.scan(scan_path);
    
    if (library.size() == 0) {
        std::cerr << utils::colors::RED << "✗ No video files found in " << scan_path << utils::colors::RESET << std::endl;
        std::cerr << utils::colors::YELLOW << "  Please check the path and try again." << utils::colors::RESET << std::endl;
        return 1;
    }
    
    std::cout << utils::colors::GREEN << "✓ Found " << library.size() << " video(s) to serve" << utils::colors::RESET << std::endl;
    std::cout << std::endl;
    
    // Step 2: Create ContentDirectory service
    std::cout << utils::colors::CYAN << "Step 2: " << utils::colors::RESET << "Initializing ContentDirectory service..." << std::endl;
    ContentDirectory contentDir(&library);
    std::cout << utils::colors::GREEN << "✓ ContentDirectory service initialized" << utils::colors::RESET << std::endl;
    std::cout << std::endl;
    
    // Step 3: Start HTTP server
    std::cout << utils::colors::CYAN << "Step 3: " << utils::colors::RESET << "Starting HTTP server..." << std::endl;
    const int HTTP_PORT = 8200;
    HTTPServer httpServer(HTTP_PORT, &library, &contentDir, server_name);
    
    if (!httpServer.start()) {
        std::cerr << utils::colors::RED << "✗ Failed to start HTTP server" << utils::colors::RESET << std::endl;
        return 1;
    }
    
    std::cout << std::endl;
    
    // Step 4: Start SSDP responder
    std::cout << utils::colors::CYAN << "Step 4: " << utils::colors::RESET << "Starting SSDP discovery service..." << std::endl;
    std::string local_ip = utils::getLocalIP();
    SSDPResponder ssdp(local_ip, HTTP_PORT, httpServer.getUUID());
    
    if (!ssdp.start()) {
        std::cerr << utils::colors::RED << "✗ Failed to start SSDP responder" << utils::colors::RESET << std::endl;
        httpServer.stop();
        return 1;
    }
    
    std::cout << std::endl;
    std::cout << utils::colors::BOLD << utils::colors::GREEN;
    std::cout << "========================================" << std::endl;
    std::cout << "  ✓ SlimDLNA Server is now running!" << std::endl;
    std::cout << "========================================" << utils::colors::RESET << std::endl;
    std::cout << utils::colors::WHITE << "Server IP:   " << utils::colors::CYAN << local_ip << utils::colors::RESET << std::endl;
    std::cout << utils::colors::WHITE << "HTTP Port:   " << utils::colors::CYAN << HTTP_PORT << utils::colors::RESET << std::endl;
    std::cout << utils::colors::WHITE << "Serving:     " << utils::colors::CYAN << library.size() << " video file(s)" << utils::colors::RESET << std::endl;
    std::cout << std::endl;
    std::cout << utils::colors::YELLOW << "📺 DLNA devices on your network can now discover and play videos." << utils::colors::RESET << std::endl;
    std::cout << utils::colors::GREY << "Press Ctrl+C to stop the server." << utils::colors::RESET << std::endl;
    std::cout << std::endl;
    std::cout << utils::colors::MAGENTA << "© 2025 NikitaY.com - High-Performance DLNA Server" << utils::colors::RESET << std::endl;
    std::cout << std::endl;
    
    // Main server loop - just wait for signals
    while (g_running) {
        sleep(1);
    }
    
    // Cleanup
    std::cout << std::endl;
    std::cout << utils::colors::YELLOW << "Stopping services..." << utils::colors::RESET << std::endl;
    ssdp.stop();
    httpServer.stop();
    
    std::cout << utils::colors::GREEN << "✓ Server stopped. Goodbye!" << utils::colors::RESET << std::endl;
    
    return 0;
}

