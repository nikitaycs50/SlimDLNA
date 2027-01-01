# Changelog

## 2.0.0

The version for 2027: control SlimDLNA from any browser at home.

### New

- **Web interface** on port 58085 with the same views, buttons and keys as the control panel in the terminal: status, videos with previews, live log and all settings. It fits on a phone. `-w`/`--web` chooses another port, `--no-web` switches it off. If the port is in use, the server runs without it.
- **PIN for other devices**: everybody at home can look, but changes from another device need the six-digit PIN that the terminal shows. It is new after every start, and locked for a minute after five wrong attempts. The computer that runs the server needs no PIN. Other websites cannot read from the web interface or control it.
- **Website**: [SlimDLNA.com](https://slimdlna.com/) with a tour, a how-to, supported TVs and articles. Its source is in `website/`.
- **License**: SlimDLNA is now open source under the MIT license.

### Fixed

- Some TVs opened the preview picture instead of playing the video. Previews were also listed as playable files, and these TVs chose them. (In 1.2.0, simple mode with `s` or `-s` avoids it.)

## 1.2.0

This release is about older TVs: finding the server, listing the videos and playing them. It also adds folders, previews and a control panel.

### Highlights

- **Folders**: The TV shows your folders instead of one long list. Use `-f`/`--flat` for the list.
- **Previews**: The TV shows a picture from each video and folder. They are created in the background and stored in `~/Library/Caches/SlimDLNA`.
- **Control panel**: When started in a terminal, the server shows its status, what is playing, all videos and the log. The log level, converting, folders and simple mode can be changed while it runs, and `r` looks for new videos. Use `--plain` for the simple log.
- **Friendlier command line**: Grouped and colored help, `-a`/`--about`, clear error messages.

### Changed behavior

- **Transcoding is now automatic.** Until now every video was re-encoded by default. Videos that older TVs can play are now sent unchanged, so skipping forwards and backwards works and the CPU stays idle. Everything else is converted. `-t` converts every video, `-nt` none.
- Converted videos are sent as MPEG-TS with H.264 and AC-3 audio, like an HD TV broadcast. Before, it was fragmented MP4, which older TVs do not support.
- If only the container or the audio is the problem (for example H.264 in MKV), the picture is passed through without re-encoding.
- The request log now needs `-v`. The normal output shows only status and errors.
- Unknown command line options are reported instead of ignored.
- The server keeps its identity between restarts, so TVs no longer list it several times. TVs will see it as a new server once after this update.

### Added

- `-p`/`--port` to choose the HTTP port.
- `-m`/`--max` to serve more or fewer than 100 videos.
- `-s`/`--simple` for TVs that reject DLNA profiles.
- Time-based seeking in converted videos (`TimeSeekRange.dlna.org`).
- `HEAD` requests, which many older TVs send before playing.
- DLNA response headers `contentFeatures.dlna.org` and `transferMode.dlna.org`.
- `Search`, sorting, and the Samsung `X_GetFeatureList` action.
- Server icons (JPEG and PNG), built into the program.
- Integration tests in `tests/`.

### Fixed

Discovery
- Standard search requests (M-SEARCH) were never answered: the `ST:` header was looked up inside `HOST:`. TVs only found the server through its announcement every 30 seconds.
- Replies to `ssdp:all` and searches by UUID, and the UUID announcements, did not follow the specification.
- The server now says goodbye when it stops, so TVs remove it from their list.
- With a VPN, Docker or virtual machines, the wrong network address could be announced.

Crashes and hangs
- The server crashed when a TV asked for 4294967295 entries, which is a common way to ask for all of them, or sent any other invalid number.
- Converted videos never ended: the connection stayed open and one CPU core was busy forever.
- While a video was being converted, all other requests had to wait.
- A device that disconnected while receiving an event could end the server.
- Folders with links to a parent folder were scanned endlessly.

Browsing
- Opening the details of the first video returned a folder, and those of all others nothing.
- Typed arguments, as sent by some older devices, were ignored and always returned the root folder.
- Invalid paging values returned negative counts.
- `&` or `<` in the server name, and invalid characters in file names, produced broken XML.
- The listing announced H.264 profiles for all files, including AVI and HEVC, and the original file size for converted videos.
- `--simple` had no effect on the video list.
- Errors were returned as successful responses.

Playback
- 10-bit videos (HDR, most HEVC files) could not be converted at all.
- Videos with `+`, `"`, `$` or `` ` `` in their name did not play. Such names could also run shell commands.
- Of two files with the same name in different folders, only one could be played.
- Range requests for the last part of a file returned the first part. Ranges past the end were not refused.
- Converted videos were announced with the type of the original file.
- Seeking in converted videos decoded everything up to the requested position.
- Phone videos recorded upright and frame rates over 30 fps at 1080p are converted to something older TVs can decode.

Scanning
- Only the 100 newest files are now opened. Before, the metadata of every file was read first.
- Cover art is no longer mistaken for the video, and hidden `._` files are skipped.

Building
- `build.sh` failed after Homebrew had upgraded a library.

### Known limitations

- HDR videos are converted without tone mapping, so their colors look pale.
- Subtitles are not sent.
- New files appear after a rescan (`r` in the control panel) or restart.

## 1.1.0

- Video transcoding for older TVs.
- Verbose logging levels.

## 1.0.0

- First version: discovery, browsing and streaming.
