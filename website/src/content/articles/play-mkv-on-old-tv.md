---
title: "Why your TV does not play MKV files, and three ways to fix it"
description: "“Unsupported file” usually means the sound or the video codec, not the MKV file itself. How to find the cause, and how to fix it for good."
published: 2027-01-01
order: 4
picture: robot
sources:
  - title: "LG: Supported video codecs for connected USB devices"
    url: https://www.lg.com/us/support/help-library/lg-tv-supported-video-codecs-for-connected-usb-devices-CT10000018-20153095976198
  - title: "Matroska: What is Matroska?"
    url: https://www.matroska.org/what_is_matroska.html
  - title: "FFmpeg documentation"
    url: https://ffmpeg.org/ffmpeg.html
---

Most TVs reject an MKV file because they cannot decode the picture or the sound inside it, often HEVC video or DTS sound. You fix it by changing the container, converting the video, or letting a media server do that while you watch.

You probably know the scene: the film plays on your computer. On the TV, you get “This file cannot be recognized”, a black picture, or a picture without sound. The file is fine. Your TV only misses one of the languages it is written in.

## MKV is a box, not a format

A video file has three layers:

- **The container** is the box. MKV, MP4 and AVI are containers.
- **The video codec** is how the picture is stored: H.264, HEVC, MPEG-4 and others.
- **The audio codec** is how the sound is stored: AAC, AC-3, DTS and others.

Your TV must understand all three. That is why one MKV file plays and the next one does not, although both end with `.mkv`.

## What the symptom tells you

| What you see | Likely cause |
|---|---|
| The file is not listed, or “unsupported” | The TV does not open MKV at all, or the codec is too new |
| Picture, but no sound | The sound is DTS, or another codec that the TV does not know |
| Sound, but a black picture | The video is HEVC, 10-bit or AV1 |
| It stutters | The bitrate or resolution is too high for the TV or the Wi-Fi |

Missing sound is not only a problem of old sets. LG, for example, states that its TVs from 2020 do not support DTS.

## Look inside the file

With [FFmpeg](https://ffmpeg.org/) installed, one command shows what is in the box:

```sh
ffprobe -v error -show_entries stream=codec_type,codec_name,profile,width,height -of compact film.mkv
```

A TV from around 2010 is usually happy with `h264`, a width up to 1920, and sound in `aac` or `ac3`. If you read `hevc`, `av1`, `High 10` or `dts`, you have found the reason.

## Fix 1: change only the box

If the video is H.264 and only the container or the sound is the problem, you can repack the file. The picture is copied, not converted. That takes a minute and costs no quality:

```sh
ffmpeg -i film.mkv -map 0:v:0 -map 0:a:0 -c:v copy -c:a aac -ac 2 -b:a 192k -movflags +faststart film.mp4
```

This is the best solution for a single file on a USB stick. The new file has the first audio track in stereo and no subtitles. Keep the original if you need the rest.

## Fix 2: convert the video

If the picture is HEVC, 10-bit or 4K, it has to be converted to H.264:

```sh
ffmpeg -i film.mkv -map 0:v:0 -map 0:a:0 -vf "scale='min(1920,iw)':-2,format=yuv420p" -c:v libx264 -crf 20 -profile:v high -level 4.1 -c:a aac -ac 2 -b:a 192k -movflags +faststart film.mp4
```

This can take as long as the film itself, or longer. You lose a little quality, and you have a second large file. HDR colors look pale without extra steps. For one film, this is fine. For a library, it is a lot of work that you repeat for every new TV.

## Fix 3: let a server do it while you watch

A media server on your computer can do both of these on the fly. It looks at the file when you press play, changes only what the TV cannot handle, and writes nothing to your disk. Your library keeps the originals, and a better TV will get them in full quality one day.

[SlimDLNA](/features/) does this automatically:

- H.264 in MP4 is sent as it is.
- H.264 in MKV keeps its picture and gets a new box, with AC-3 sound where needed.
- Everything else becomes H.264 with up to 1080p.

You do not have to know which file is which. The TV finds the server in its list of sources, and you choose a film. Here is [how to set it up on a Mac](/articles/dlna-server-on-mac/).

Two limits you should know: some older TVs cannot skip forward in a converted video, and SlimDLNA does not send subtitles yet.

## Which fix is right for you?

- **One film, tonight, on a USB stick:** fix 1, and fix 2 if that is not enough.
- **A folder full of films:** fix 3.
- **A new TV is planned anyway:** keep your originals, and do not convert anything for the old one.
