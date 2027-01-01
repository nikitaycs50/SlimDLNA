<p align="center">
  <img src="docs/assets/banner.png" alt="SlimDLNA: stream your Mac's videos to any TV, even an old one" width="800">
</p>

# SlimDLNA - High-Performance DLNA Media Server
**[SlimDLNA.com](https://slimdlna.com/)**, by [NikitaY.com](https://nikitay.com)

A lightweight DLNA/UPnP media server for macOS, written in C++ with FFmpeg integration. Stream your video collection to any DLNA-compatible device on your local network, with special care for older TVs.

[Quickstart](docs/QUICKSTART.md) · [Changelog](CHANGELOG.md) · [Website](https://slimdlna.com/)

## Features

- 📺 **Made for old TVs**: Videos that an older TV can play are sent as they are, all others are converted while you watch
- 📁 **Your folders on the TV**: Browse your videos the way you have organized them
- 🖼️ **Previews**: The TV shows a picture from each video
- 🎛️ **Control panel**: See what is playing, read the log and change settings while the server runs
- 📱 **Web interface**: The same controls in any browser at home, also on your phone
- 📡 **DLNA/UPnP**: SSDP discovery, ContentDirectory (browse, search, sort) and ConnectionManager services
- ⚡ **Seeking**: By position in original files, by time in converted ones

<p align="center">
  <img src="docs/assets/control-panel.png" alt="Control panel in the terminal: server status, videos that are playing, devices and the latest log messages" width="800">
</p>

<p align="center">
  <img src="docs/assets/web-interface.png" alt="Web interface in a browser: list of videos with preview pictures, and buttons for all settings" width="800">
</p>

## Supported Video Formats

MP4 (`.mp4`, `.m4v`), MKV (`.mkv`), AVI (`.avi`), MOV (`.mov`), WMV (`.wmv`), FLV (`.flv`), WebM (`.webm`) and MPEG (`.mpg`, `.mpeg`), with any codec your FFmpeg can decode.

## Requirements

- macOS
- CMake 3.18 or later
- FFmpeg, libmicrohttpd and pkg-config

## Installation

### 1. Install Dependencies

```bash
brew install cmake pkg-config ffmpeg libmicrohttpd
```

### 2. Build from Source

```bash
git clone https://github.com/nikitaycs50/SlimDLNA.git
cd SlimDLNA
./build.sh
```

The compiled binary is `build/slimdlna`. To install it system-wide, run `sudo make install` in the `build` directory.

## Usage

```bash
slimdlna [options] [folder]
```

Without a folder, the server uses `~/Movies`.

| Option | Meaning |
|---|---|
| `-n`, `--name NAME` | Name shown on the TV (default: SlimDLNA) |
| `-p`, `--port PORT` | Port for TVs (default: 8200) |
| `-m`, `--max COUNT` | Serve the COUNT most recently modified videos (default: 100) |
| `-f`, `--flat` | Show one list, newest first, instead of your folders |
| `--no-thumbnails` | No preview pictures |
| `-t`, `--transcode` | Convert every video, even TV-compatible ones |
| `-nt`, `--notranscode` | Never convert, always send the original file |
| `-s`, `--simple` | Do not announce DLNA profiles, for very old or problematic TVs |
| `-w`, `--web PORT` | Port of the web interface (default: 58085) |
| `--no-web` | No web interface |
| `-v`, `-vv`, `-vvv` | Log requests, details, or everything including SOAP messages |
| `--plain` | Print a simple log instead of the control panel |
| `-a`, `--about`, `--version` | Show version and system information |
| `-h`, `--help` | Show the help |

```bash
slimdlna ~/Videos                        # Convert only what older TVs cannot play
slimdlna -nt ~/Videos                    # Modern TV: original files only
slimdlna -s -t ~/Videos                  # Maximum compatibility
slimdlna -m 1000 -n "Home Movies" /Volumes/Disk/Videos
```

### Control Panel

The control panel opens when the server is started in a terminal. If the output goes to a file or another program, or with `--plain`, the server prints a simple log.

| Key | Action |
|---|---|
| `1` `2` `3` or `Tab` | Status, videos, log |
| `↑` `↓` `PgUp` `PgDn` `Home` `End` | Scroll |
| `v` / `V` | More / less detail in the log |
| `t` | Convert videos: automatic, always, never |
| `f` | Show folders or one list on the TV |
| `s` | Simple mode on or off |
| `r` | Look for new and deleted videos |
| `w`, `c` | In the log: wrap long lines, clear |
| `?` | Help |
| `q` | Stop the server |

Changes apply immediately. Leave the list on the TV and open it again to see them.

### Web Interface

Open <http://localhost:58085> on the computer that runs the server, or the address from the status view on another device. Views, buttons and keys are the same as in the control panel.

Everybody in your home network can see the status, the videos and the log. To change a setting or stop the server from another device, enter the PIN from the status view (with `--plain`, it is printed at the start). The PIN is new after every start. On the same computer, no PIN is needed.

The connection is not encrypted. That is fine at home, but do not open the port to the internet. To switch the web interface off, use `--no-web`.

### Folders

The TV shows the same folders as your disk, starting at the folder you pass to the server. Folders without videos are left out. Names are sorted like in the Finder, so "Episode 2" comes before "Episode 10".

Only the 100 most recently modified videos are served by default. For a larger collection, raise the limit with `--max`. Starting then takes longer, because the server reads the details of each video.

### Previews

Previews are created in the background after the start, and stored in `~/Library/Caches/SlimDLNA` (or `$XDG_CACHE_HOME/SlimDLNA`). You can delete that folder at any time.

## Compatibility with Older TVs

By default, the server decides for each video:

| Video | What the TV gets | CPU use | Seeking |
|---|---|---|---|
| MP4 with H.264 (8-bit, up to 1080p, level 4.1) and AAC stereo, AC-3 or MP3 | Original file | None | By position |
| MPEG program stream with MPEG-1/2 video and AC-3 or MP2 audio | Original file | None | By position |
| Such H.264 video in another container (MKV, MOV, FLV) or with other audio | Original picture in MPEG-TS, AC-3 audio | Low | By time |
| Everything else: HEVC, 10-bit, 4K, VP9, rotated phone videos, ... | H.264 Main profile, up to 1080p, with AC-3 audio in MPEG-TS | High | By time |

If a TV has problems, try these options. In the control panel, you can switch them while the server runs:

1. **`-t`** if some videos do not play. It converts everything to the safest format.
2. **`-s`** if the list is empty or videos are shown as unsupported. It leaves out all DLNA profile information.
3. **`-f`** if the TV shows folders, but no videos in them.
4. All of them together: `-s -t -f`.

Some older TVs do not support seeking by time, so they cannot skip in converted videos.

## How It Works

1. **Scanning**: The server recursively scans the specified directory for video files
2. **Selection**: The most recently modified videos are selected, up to the limit
3. **Metadata Extraction**: FFmpeg extracts detailed metadata (duration, resolution, codec, bitrate) from each video
4. **SSDP Discovery**: The server announces itself on the network via SSDP multicast (239.255.255.250:1900)
5. **Previews**: FFmpeg creates a picture of each video in the background
6. **DLNA Serving**: Devices can browse the video library and stream content via HTTP on port 8200

## Network Configuration

- **SSDP Port**: 1900 (UDP, multicast)
- **HTTP Port**: 8200 (TCP, change with `-p`)
- **Web Interface**: 58085 (TCP, change with `-w`, off with `--no-web`)
- **Protocol**: DLNA/UPnP 1.0

Make sure these ports are not blocked by your firewall.

## Connecting DLNA Devices

Once the server is running:

1. **Smart TVs**: Look for "SlimDLNA" in your TV's media server list
2. **Game Consoles**: Check the media player app for available servers
3. **Mobile Apps**: Use any DLNA client app (e.g., BubbleUPnP, VLC)
4. **Computers**: Use VLC, Kodi, or any UPnP/DLNA client

## Troubleshooting

### No Videos Found

- Verify the directory path exists and contains video files
- Check that video files have supported extensions
- Ensure you have read permissions for the directory

### Devices Can't Discover Server

- Ensure both server and devices are on the same network
- Check firewall settings (allow ports 1900 and 8200, and 58085 for the web interface)
- Some networks block multicast traffic - check router settings
- Check the server IP shown at startup: it must be in the same network as the TV

### Port Already in Use

If port 8200 is used by another application, choose a different one with `-p`. If port 58085 is in use, the server starts without the web interface. Choose another port with `-w`.

### A Video Does Not Play

See [Compatibility with Older TVs](#compatibility-with-older-tvs). With `-vv` (or `v` in the control panel), the log shows FFmpeg's error messages. With `-vvv`, it shows every request of the TV and every answer.

### FFmpeg Errors

If you see FFmpeg-related errors during scanning:

```bash
# Verify FFmpeg installation
ffmpeg -version

# Reinstall if needed
brew reinstall ffmpeg
```

## Development

### Components

| File | Task |
|---|---|
| `scanner.cpp` | Finds video files and reads their metadata with FFmpeg |
| `main.cpp` | Starts and stops everything |
| `cli.cpp` | Command line options and help |
| `tui.cpp` | Control panel in the terminal |
| `web_server.cpp` | Web interface: page, JSON interface and PIN. The page itself is in `web/` |
| `control.h` | What both control panels show and can do |
| `server_state.cpp` | Everything that can change while the server runs: library, settings, active streams, devices |
| `media.cpp` | Video library, folders and DIDL-Lite XML |
| `thumbnails.cpp` | Creates and stores the previews |
| `delivery.cpp` | Decides how each video is sent (original, repackaged or converted) and its DLNA profile |
| `transcoder.cpp` | Converts a video while it is being watched |
| `ffmpeg_process.cpp` | Runs the `ffmpeg` program |
| `utils.cpp` | Log, text and network helpers |
| `http_server.cpp` | Streaming, UPnP control and events, based on libmicrohttpd |
| `content_directory.cpp` | ContentDirectory service |
| `soap.cpp` | Reading and writing SOAP messages |
| `ssdp.cpp` | Discovery via multicast |
| `device.cpp` | UPnP device and service descriptions |

The icons in `icons/` and the page in `web/` are compiled into the program. The website [SlimDLNA.com](https://slimdlna.com/) is in `website/`, see its [README](website/README.md).

### Tests

The tests start the server and act like a TV: they discover it, browse, and play generated sample videos. Two more parts operate the control panel and the web interface. They need Python 3 and take about 15 seconds.

```bash
cd build && ctest -j3 --output-on-failure
```

### Version Number

The version is set in `CMakeLists.txt`. The build number in `version.txt` increases with every CMake run.

## License

[MIT](LICENSE)

## Contributing

Contributions are welcome! Areas for improvement:

- Subtitle streaming
- HDR tone mapping
- Cross-platform support (Linux, Windows)

## Credits

**Created by NikitaY.com**

Built with ❤️ using C++17, FFmpeg, and libmicrohttpd.

- Website: [https://slimdlna.com](https://slimdlna.com/)
- Author: [https://nikitay.com](https://nikitay.com)
- High-performance media solutions for developers

---

**Note**: This server is designed for local network use only. Do not expose it to the public internet without proper security measures.

© 2025-2027 NikitaY.com. Released under the [MIT license](LICENSE).

