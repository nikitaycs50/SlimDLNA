# Quickstart Guide: SlimDLNA

1. **Install Homebrew (if not already installed):**
   ```bash
   /bin/bash -c "$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)"
   ```

2. **Install dependencies (CMake, FFmpeg, and compiler):**
   ```bash
   brew install cmake ffmpeg libmicrohttpd
   ```

3. **Clone the repository:**
   ```bash
   git clone https://github.com/nikitaycs50/SlimDLNA.git
   cd SlimDLNA
   ```

4. **Build the project:**
   ```bash
   mkdir build
   cd build
   cmake ..
   make
   ```

5. **Run SlimDLNA:**
   ```bash
   ./slimdlna --help
   # Example:
   ./slimdlna --path /path/to/your/videos
   ```

That’s it! You’re ready to stream.
For more options and information, see the [README.md](README.md) in the repository.