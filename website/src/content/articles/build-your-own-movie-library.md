---
title: "How to build a movie library that is really yours"
description: "Where to get films without copy protection, which format to store, how to name folders, how much space you need, and how not to lose it all."
published: 2027-01-01
order: 2
picture: alps
sources:
  - title: "Internet Archive: Feature films"
    url: https://archive.org/details/feature_films
  - title: "Duke University School of Law: Public Domain Day"
    url: https://web.law.duke.edu/cspd/publicdomainday/
  - title: "FFmpeg documentation"
    url: https://ffmpeg.org/documentation.html
---

A personal film library needs three things: files that nobody can revoke, an order you understand in ten years, and a second copy. Everything else is optional. This guide goes through all three.

## Where the films come from

**Your own recordings.** Start here. Phone videos, old camcorder tapes and family films are the only part of your library that cannot be bought again. Get them off the phone and out of the chat app, in original quality.

**Shops and filmmakers without copy protection.** Some independent filmmakers, festivals, comedians and concert labels sell normal video files. Look for the words “DRM-free” or “download”. After the payment, the file is on your disk, and that is the end of the story.

**The public domain.** When copyright ends, a film belongs to everyone. In the United States, films published in 1931 or earlier are now free, and a new year is added every January. The Internet Archive offers thousands of films to download, from *Nosferatu* to *The General*. Copyright terms differ between countries, so check the rules where you live. Music and restorations can have their own rights.

**Discs.** DVDs and Blu-rays are cheap, especially used, and remain the way to own most mainstream films. Keep them, even if you rarely use them. Whether you may copy a disc for yourself depends on your country. Most commercial discs are protected, and in many places, including the United States, it is illegal to break that protection even for a disc you own. Please look up the law before you do it.

## Which format to store

If you can choose, take **MP4 with H.264 video and AAC sound**. It plays on practically everything made since 2010, including old TVs, phones and game consoles.

Do not convert what you already have just to make it uniform. Every conversion costs a little quality, and originals can always be converted later. If a TV does not understand a format, a media server can [convert it while you watch](/articles/play-mkv-on-old-tv/) and leave your file as it is.

For 4K and HDR, HEVC is the usual choice. It looks excellent on a modern TV, but older ones cannot read it.

## How much space you need

| Kind of video | Typical size |
|---|---|
| DVD quality, one film | 1 to 5 GB |
| Full HD, one film | 4 to 12 GB |
| Blu-ray quality | 20 to 40 GB |
| Phone video in Full HD, one hour | 4 to 8 GB |

A 4 TB disk holds around 500 films in Full HD. An external disk is fine, and an old Mac with a big disk makes a good place for the library.

## Folders and names that last

Skip the special software and let the folders do the work. Every TV, computer and media server understands them.

```text
Films/
  Nosferatu (1922).mkv
  The General (1926).mp4
Series/
  My Series/
    Season 1/
      Episode 1.mp4
      Episode 2.mp4
Family/
  2026/
    Beach day.mp4
```

- **Write the year after the title.** It tells remakes apart, and sorts nicely.
- **Keep folders shallow.** With a remote control, every level costs clicks. Two or three are enough.
- **Put the number at the end of an episode.** Good software lists “Episode 2” before “Episode 10”.
- **Name family videos by what happened.** `Beach day.mp4` will still mean something in 2040. `IMG_4471.MOV` will not.

## Keep two copies, one of them elsewhere

Every disk fails one day. The common advice for backups is easy to remember: three copies, on two different devices, one of them in another place. For a film library, a relaxed version is realistic:

1. The library itself, on your computer or an external disk.
2. A second disk that you connect once a month and update.
3. For the family videos, which are irreplaceable, one more copy outside your home. That can be a disk at a friend's place or encrypted cloud storage.

Test your backup once a year by playing a few random files from it. A backup you have never opened is only a hope.

## Get it onto the TV

You could copy films to a USB stick. It works until the first file that is larger than 4 GB, which sticks in the common FAT32 format cannot hold, or the first format your TV does not know.

A media server is more comfortable. It runs on your computer, and the TV finds it over your home network. You have several options, from a simple DLNA server to a complete platform with posters and user accounts. We compare them in [DLNA, Plex or Jellyfin](/articles/dlna-vs-plex-vs-jellyfin/). If you have a Mac and like to keep it simple, [set up SlimDLNA](/articles/dlna-server-on-mac/), and your folders appear on the TV as you named them.
