---
title: "How to set up a DLNA server on a Mac"
description: "macOS has no built-in DLNA server. Here is how to stream videos from your Mac to any TV, step by step, with fixes for the most common problems."
published: 2027-01-01
order: 3
picture: city
sources:
  - title: "DLNA: Frequently asked questions"
    url: https://dlna.org/faq
  - title: "Homebrew"
    url: https://brew.sh/
---

Your TV can probably play videos from your Mac, without a cable and without a streaming box. The missing piece is a small program on the Mac that speaks DLNA. This guide explains what that means and sets it up in about ten minutes.

## What is a DLNA server?

A DLNA server is a program that offers videos to other devices at home. DLNA is the common language: the **server** lists and sends the videos, and a player, for example your TV, shows them. They find each other over the home network without an address or a password.

The organization behind DLNA closed in 2017, because its work was done. The standard lives on in hundreds of millions of devices, and that is the good part: a TV from 2011 and a TV from last year understand the same server.

## Does macOS have a DLNA server?

No. macOS can share media with Apple devices, and AirPlay can send the screen to an Apple TV or a TV with AirPlay. An older TV understands neither. For that, you need a program.

Well-known choices are Plex, Jellyfin, Universal Media Server, Serviio and our own SlimDLNA. The big ones manage a library with posters and accounts. SlimDLNA only shows your folders and plays your files. We explain the differences in [DLNA, Plex or Jellyfin](/articles/dlna-vs-plex-vs-jellyfin/). The steps below use SlimDLNA.

## Before you start

- Your Mac and your TV are on the same home network. Guest networks do not work, because they keep devices apart.
- You have a folder with videos. `~/Movies` is the default.
- You have [Homebrew](https://brew.sh/), the usual way to install such tools on a Mac.

## Set it up

Open the Terminal app. Install the tools, then download and build the program:

```sh
brew install cmake pkg-config ffmpeg libmicrohttpd
git clone https://github.com/nikitaycs50/SlimDLNA.git
cd SlimDLNA
./build.sh
```

Start it with your folder:

```sh
./build/slimdlna ~/Movies
```

If macOS asks about incoming connections, choose Allow. A control panel opens and shows the status of the server.

The page [Get SlimDLNA](/get/) has the same steps with more explanation.

## Find the server on your TV

Take the remote and open the list of sources or the media player. On older LG TVs it is called SmartShare, on older Samsung TVs AllShare, on many Sony TVs Media Server. Choose **SlimDLNA**, open a folder and play something.

On the Mac, “Now playing” shows the film, and whether the TV gets the original file or a converted version.

## If the TV does not show the server

Almost always, one of these four is the reason:

1. **The firewall.** In System Settings, open Network, then Firewall. Allow incoming connections for `slimdlna`.
2. **Different networks.** Many routers have a second Wi-Fi for guests. Both devices must be in the main one.
3. **A VPN on the Mac.** It can redirect the announcement of the server. Switch it off for a test.
4. **The router.** Some do not pass announcements between Wi-Fi and cable. Look for settings named “AP isolation” or “IGMP snooping”.

## If a video does not play

Older TVs know only a few formats. SlimDLNA converts the others by itself, but it cannot know every quirk. Press <kbd>t</kbd> in the control panel until it says “Converting: always”, go back on the TV, and open the folder again. If the list looks wrong, press <kbd>s</kbd> for simple mode.

More about formats is in [why your TV does not play MKV](/articles/play-mkv-on-old-tv/).

## Make it comfortable

**Control it from the sofa.** The control panel shows a web address. Open it on your phone, and you have the same buttons there.

**Keep the Mac awake.** A sleeping Mac sends no films. Start the server like this, and the Mac stays awake until you stop it:

```sh
caffeinate -i ./build/slimdlna ~/Movies
```

**Serve more videos.** The newest 100 are included by default. For a big collection, add `-m 2000`.

**Use an old Mac.** Sending original files is hardly any work. A Mac mini from ten years ago is enough, as long as it does not have to convert 4K.

## Is it safe?

DLNA has no passwords. Everyone on your home network can see and play the videos that you serve. At home, that is the idea. Do not open the ports to the internet, and do not serve a private folder on a network that you share with strangers.
