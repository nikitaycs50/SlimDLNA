# Quickstart Guide: SlimDLNA

1. **Install Homebrew (if not already installed):**
   ```bash
   /bin/bash -c "$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)"
   ```

2. **Install the dependencies:**
   ```bash
   brew install cmake pkg-config ffmpeg libmicrohttpd
   ```

3. **Get the source code:**
   ```bash
   git clone https://github.com/nikitaycs50/SlimDLNA.git
   cd SlimDLNA
   ```

4. **Build:**
   ```bash
   ./build.sh
   ```

5. **Start the server with your video folder:**
   ```bash
   ./build/slimdlna ~/Movies
   ```

6. **On your TV**, open the media player or source list and choose **SlimDLNA**.

The control panel in the terminal shows what is playing. Press `?` for help and `q` to stop the server. The same controls are in your browser at <http://localhost:58085>. To use them on your phone, open the address that the panel shows, and enter its PIN.

## If something does not work

| Problem | Try |
|---|---|
| The TV does not list the server | Allow incoming connections for `slimdlna` in the macOS firewall. The TV must be on the same network. |
| The server is listed, but shows no videos | `./build/slimdlna -s ~/Movies` |
| A video does not play | `./build/slimdlna -t ~/Movies`, or press `t` in the control panel |
| Folders are shown, but look empty | `./build/slimdlna -f ~/Movies`, or press `f` |
| Some videos are missing | Only the 100 newest are served. Raise the limit: `./build/slimdlna -m 1000 ~/Movies` |
| Still no luck | Open the log with `3`, press `v` until it shows `-vvv`, and look at what the TV asks for |

For all options and details, see the [README](../README.md).
