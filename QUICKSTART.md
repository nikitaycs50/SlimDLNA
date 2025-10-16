# Quick Start Guide

**SlimDLNA by [NikitaY.com](https://nikitay.com)**

## Installation (5 minutes)

### 1. Install Dependencies

```bash
# Install Homebrew (if not already installed)
/bin/bash -c "$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)"

# Install all required packages
brew install cmake ffmpeg libmicrohttpd pkg-config
```

### 2. Build the Server

```bash
# Option A: Use the build script (recommended)
./build.sh

# Option B: Manual build
mkdir build && cd build
cmake ..
make
```

### 3. Run the Server

```bash
# From the build directory
cd build

# Default mode (transcoding for old TVs)
./slimdlna

# Direct streaming (faster, for modern devices)
./slimdlna -nt ~/Videos

# With custom name
./slimdlna --name "My Videos"
```

## First Time Usage

1. **Prepare your videos**: Place video files in `~/Movies/` or prepare another directory
   
2. **Start the server**:
   ```bash
   ./slimdlna
   ```

3. **Connect your device**:
   - Open your Smart TV's media player
   - Look for "SlimDLNA Media Server"
   - Browse and play your videos!

## Supported Devices

- ✅ Smart TVs (Samsung, LG, Sony, etc.)
- ✅ Game Consoles (PlayStation, Xbox)
- ✅ Streaming Devices (Roku, Fire TV)
- ✅ Mobile Apps (VLC, BubbleUPnP, etc.)
- ✅ Desktop Players (VLC, Kodi, Windows Media Player)

## Common Commands

```bash
# Default (transcoding enabled for old TVs)
./slimdlna

# Direct streaming (no transcoding, faster)
./slimdlna -nt

# Custom directory
./slimdlna ~/Videos

# Verbose mode
./slimdlna -vv

# Show help
./slimdlna --help

# Stop server
Press Ctrl+C
```

## Verify Installation

After building, verify the installation:

```bash
cd build
./slimdlna --help
```

You should see the usage information.

## What Gets Served?

- **Location**: Videos from specified directory (default: `~/Movies/`)
- **Recursive**: Scans all subdirectories
- **Limit**: 100 most recently modified videos
- **Formats**: MP4, MKV, AVI, MOV, WMV, FLV, WebM, MPEG

## Ports Used

- **1900/UDP**: SSDP device discovery (multicast)
- **8200/TCP**: HTTP streaming server

Make sure these aren't blocked by your firewall!

## Troubleshooting

### Build fails?
```bash
# Check dependencies
brew list cmake ffmpeg libmicrohttpd

# Reinstall if needed
brew reinstall cmake ffmpeg libmicrohttpd
```

### No videos found?
```bash
# Check directory exists
ls -la ~/Movies/

# Verify video files
ls ~/Movies/*.mp4
```

### Can't connect from TV?
1. Ensure both are on same WiFi network
2. Check firewall settings
3. Try restarting the server

## Next Steps

- Read the full [README.md](README.md) for detailed documentation
- Check the source code in `src/` for customization
- Enjoy streaming your videos! 🎬

---

**Created by [NikitaY.com](https://nikitay.com)** - High-performance media solutions

© 2025 NikitaY.com

