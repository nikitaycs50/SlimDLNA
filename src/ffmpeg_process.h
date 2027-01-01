#ifndef FFMPEG_PROCESS_H
#define FFMPEG_PROCESS_H

#include <atomic>
#include <string>
#include <vector>
#include <sys/types.h>

// Runs the ffmpeg program and reads its output. Its error messages go to the log.
class FFmpegProcess {
public:
    FFmpegProcess() = default;
    ~FFmpegProcess();
    FFmpegProcess(const FFmpegProcess&) = delete;
    FFmpegProcess& operator=(const FFmpegProcess&) = delete;
    
    // Is the ffmpeg program installed?
    static bool isAvailable();
    
    // Start ffmpeg with the given arguments. A background process gets less CPU
    // time, so that it does not disturb a video that is being converted
    bool start(const std::vector<std::string>& arguments, bool background = false);
    
    // Wait until there is output, or until ffmpeg has ended.
    // False if stopping was set, on errors, and after timeout_seconds (0 = no limit)
    bool waitForOutput(const std::atomic<bool>& stopping, int timeout_seconds = 0);
    
    // Number of bytes that can be read right now
    int available() const;
    
    // Read after waitForOutput. Returns 0 at the end of the output, -1 on errors
    ssize_t read(char* buffer, size_t max);
    
    // After the end of the output: did ffmpeg finish without errors?
    bool succeeded();
    
    // End ffmpeg if it still runs, and release its resources
    void stop();
    
private:
    int output_ = -1;
    int errors_ = -1;
    pid_t pid_ = -1;
    std::string error_line_;
    
    void readErrors();
};

#endif // FFMPEG_PROCESS_H
