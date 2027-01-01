#!/usr/bin/env python3
"""Integration tests for SlimDLNA. They act like a TV: discover, browse, play.

Usage: integration_test.py path/to/slimdlna [ServerTest | PanelTest | WebTest | ServerTest.test_browse ...]
Needs ffmpeg and ffprobe. Sample videos are generated, nothing is downloaded.
"""
import http.client
import fcntl
import html
import json
import os
import pty
import re
import shutil
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import termios
import threading
import time
import unittest
import xml.dom.minidom
from concurrent.futures import ThreadPoolExecutor

BINARY = os.path.abspath(sys.argv.pop(1)) if len(sys.argv) > 1 else "build/slimdlna"
ODD_NAME = "A+B & C's \"q\" $HOME `id` \u00e9 100%25.mkv"

SOUND = "-f lavfi -i sine=d=6 "
H264 = "-c:v libx264 -preset veryfast -pix_fmt yuv420p "


def video(size, rate=25, seconds=6):
    return f"-f lavfi -i testsrc2=s={size}:r={rate}:d={seconds} "


SAMPLES = {
    # Plays on old TVs as it is
    "direct.mp4": video("320x240") + SOUND + H264 + "-profile:v main -c:a aac -ac 2",
    "dvd.mpg": video("720x576") + SOUND + "-c:v mpeg2video -c:a ac3",
    # Same name in another folder, different picture size
    "sub/direct.mp4": video("160x120") + H264 + "-profile:v main",
    # Only the container has to change
    ODD_NAME: video("320x240") + SOUND + H264 + "-profile:v main -c:a aac",
    # Has to be converted
    "xvid.avi": video("320x240", seconds=4) + "-c:v mpeg4",
    "hdr4k.mp4": video("3840x2160", 60, 0.5) + "-c:v libx265 -preset ultrafast -x265-params log-level=none -pix_fmt yuv420p10le",
    "odd.mkv": video("321x241", seconds=2) + "-c:v ffv1",
    "Series & more/Season 10/Episode 1.mp4": video("160x120", seconds=1) + H264,
    "Series & more/Season 2/Episode 11.mp4": video("160x120", seconds=1) + H264,
    "Series & more/Season 2/Episode 2.mp4": video("160x120", seconds=1) + H264,
}


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def environment():
    """Keep test previews out of the user's real cache."""
    return {**os.environ, "XDG_CACHE_HOME": os.path.join(MediaTest.directory.name, "cache"), "TERM": "xterm-256color",
            "LC_ALL": "en_US.UTF-8"}


class Server:
    count = 0

    def __init__(self, media, *options, port=None):
        # The identity depends on the name. A unique one makes sure that tests never
        # affect a real server on this computer
        Server.count += 1
        if "-n" not in options:
            options += ("-n", f"Test {os.getpid()} {Server.count}")
        self.port = port or free_port()
        self.web_port = free_port()
        self.log = tempfile.TemporaryFile("w+")
        self.process = subprocess.Popen([BINARY, "-vv", "-p", str(self.port), "--web", str(self.web_port), *options, media], stdout=self.log,
                                        stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL, cwd="/", env=environment())
        for _ in range(100):
            try:
                socket.create_connection(("127.0.0.1", self.port), 1).close()
                return
            except OSError:
                time.sleep(0.1)
        raise RuntimeError("server did not start:\n" + self.output())

    def output(self):
        self.log.seek(0)
        return self.log.read()

    def wait_for_output(self, pattern):
        """The server accepts requests from TVs before it has printed everything."""
        for _ in range(100):
            if match := re.search(pattern, self.output()):
                return match
            time.sleep(0.1)
        raise AssertionError(f"{pattern!r} not printed:\n" + self.output())

    def request(self, method, url, body=None, headers=None, limit=None):
        c = http.client.HTTPConnection("127.0.0.1", self.port, timeout=15)
        try:
            c.request(method, url, body, headers or {})
            r = c.getresponse()
            return r.status, {k.lower(): v for k, v in r.getheaders()}, r.read(limit)
        finally:
            c.close()

    def web(self, method, url, body=None, cookie=None, host=None, header=True, source=None):
        """A request to the web interface. Returns the status, headers and decoded answer."""
        address = ("127.0.0.1", self.web_port)
        c = http.client.HTTPConnection(*address, timeout=15, source_address=(source, 0) if source else None)
        headers = {"Host": host or f"127.0.0.1:{self.web_port}"}
        if header:
            headers["X-SlimDLNA"] = "1"
        if cookie:
            headers["Cookie"] = cookie
        try:
            c.request(method, url, body, headers)
            r = c.getresponse()
            data = r.read()
            headers = {k.lower(): v for k, v in r.getheaders()}
            return r.status, headers, json.loads(data) if headers["content-type"] == "application/json" else data
        finally:
            c.close()

    def soap(self, action, arguments="", service="ContentDirectory", header=True):
        urn = f"urn:schemas-upnp-org:service:{service}:1"
        body = (f'<?xml version="1.0"?><s:Envelope xmlns:s="http://schemas.xmlsoap.org/soap/envelope/"><s:Body>'
                f'<u:{action} xmlns:u="{urn}">{arguments}</u:{action}></s:Body></s:Envelope>')
        status, _, data = self.request("POST", f"/control/{service}", body.encode(),
                                       {"SOAPACTION": f'"{urn}#{action}"'} if header else {})
        xml.dom.minidom.parseString(data)
        return status, data.decode()

    def browse(self, object_id="0", flag="BrowseDirectChildren", start="0", count="0", sort=""):
        status, data = self.soap("Browse", f"<ObjectID>{object_id}</ObjectID><BrowseFlag>{flag}</BrowseFlag>"
                                 f"<Filter>*</Filter><StartingIndex>{start}</StartingIndex>"
                                 f"<RequestedCount>{count}</RequestedCount><SortCriteria>{sort}</SortCriteria>")
        return status, parse_listing(data)

    def item(self, title, width=None):
        return next(i for i in self.browse()[1]["items"]
                    if i["title"] == title and (width is None or i["resolution"].startswith(f"{width}x")))

    def kill(self):
        if self.process.poll() is None:
            self.process.kill()
            self.process.wait()

    def stop(self):
        self.process.send_signal(signal.SIGINT)
        try:
            code = self.process.wait(10)
        except subprocess.TimeoutExpired:
            self.process.kill()
            self.process.wait()
            code = "did not stop"
        if "Sanitizer" in self.output() or "runtime error:" in self.output():
            print(self.output(), file=sys.stderr)  # Only in builds with -fsanitize=...
        self.log.close()
        return code


class Panel:
    """The control panel in a pseudo terminal, with its own copy of the videos."""

    def __init__(self, media):
        copy = os.path.join(os.path.dirname(media), "panel media")
        if not os.path.exists(copy):
            shutil.copytree(media, copy, ignore=shutil.ignore_patterns("loop"))
        self.server = Server.__new__(Server)
        self.server.port = free_port()
        self.server.web_port = free_port()
        self.terminal, child = pty.openpty()
        self.resize(30, 120)
        Server.count += 1
        self.process = subprocess.Popen(
            [BINARY, "-p", str(self.server.port), "--web", str(self.server.web_port), "-n", f"Test {os.getpid()} {Server.count}", copy], stdin=child,
            stdout=child, stderr=child, env=environment(), start_new_session=True,
            preexec_fn=lambda: fcntl.ioctl(0, termios.TIOCSCTTY, 0))
        os.close(child)
        self.output = b""
        self.screen = []
        self.lock = threading.Lock()
        self.reader = threading.Thread(target=self.read, daemon=True)
        self.reader.start()

    def resize(self, rows, columns):
        fcntl.ioctl(self.terminal, termios.TIOCSWINSZ, struct.pack("HHHH", rows, columns, 0, 0))

    def read(self):
        while True:
            try:
                data = os.read(self.terminal, 65536)
            except OSError:
                return
            if not data:
                return
            with self.lock:
                self.output += data
                end = self.output.rfind(b"\x1b[?2026l")
                start = self.output.rfind(b"\x1b[?2026h", 0, max(end, 0))
                if start >= 0:
                    text = re.sub(r"\x1b\[[?0-9;]*[A-Za-z]", "", self.output[start:end].decode(errors="replace"))
                    self.screen = text.split("\r\n")

    def wait(self, text, rows=None):
        for _ in range(80):
            with self.lock:
                if any(text in line for line in self.screen) and (rows is None or len(self.screen) == rows):
                    return
            time.sleep(0.1)
        raise AssertionError(f"{text!r} not shown:\n" + "\n".join(self.screen))

    def press(self, keys, expected=None):
        os.write(self.terminal, keys.encode())
        if expected:
            self.wait(expected)

    def close(self):
        if self.process.poll() is None:
            self.process.kill()
        self.process.wait()
        self.reader.join(2)
        os.close(self.terminal)


def parse_listing(data):
    def number(tag):
        m = re.search(f"<{tag}>(-?\\d+)</{tag}>", data)
        return int(m.group(1)) if m else None

    result = {"returned": number("NumberReturned"), "total": number("TotalMatches"), "items": [], "folders": []}
    m = re.search("<Result>(.*)</Result>", data, re.S)
    if m:
        didl = xml.dom.minidom.parseString(html.unescape(m.group(1)).encode())
        for folder in didl.getElementsByTagName("container"):
            result["folders"].append({"id": folder.getAttribute("id"), "parent": folder.getAttribute("parentID"),
                                      "children": int(folder.getAttribute("childCount")),
                                      "title": folder.getElementsByTagName("dc:title")[0].firstChild.data})
        for item in didl.getElementsByTagName("item"):
            # A second <res> with a picture makes some TVs open that instead of the video
            (res,) = item.getElementsByTagName("res")
            assert res.getAttribute("protocolInfo").startswith("http-get:*:video/"), res.toxml()
            result["items"].append({
                "id": item.getAttribute("id"),
                "parent": item.getAttribute("parentID"),
                "pictures": [re.sub("^http://[^/]*", "", a.firstChild.data)
                             for a in item.getElementsByTagName("upnp:albumArtURI")],
                "title": item.getElementsByTagName("dc:title")[0].firstChild.data,
                "url": re.sub("^http://[^/]*", "", res.firstChild.data),
                "protocol": res.getAttribute("protocolInfo"),
                "size": res.getAttribute("size"),
                "resolution": res.getAttribute("resolution"),
                "duration": res.getAttribute("duration")})
    return result


def probe(data):
    out = subprocess.run(["ffprobe", "-v", "error", "-of", "json", "-show_streams", "-show_format", "-"], input=data,
                         capture_output=True, check=False).stdout
    info = json.loads(out)
    streams = {s["codec_type"]: s for s in info.get("streams", [])}
    return info["format"]["format_name"], streams.get("video"), streams.get("audio")


class MediaTest(unittest.TestCase):
    """Creates the sample videos."""

    @classmethod
    def setUpClass(cls):
        MediaTest.directory = tempfile.TemporaryDirectory(ignore_cleanup_errors=True)
        cls.addClassCleanup(MediaTest.directory.cleanup)
        media = os.path.join(cls.directory.name, "media")
        for name in SAMPLES:
            os.makedirs(os.path.dirname(os.path.join(media, name)), exist_ok=True)

        def generate(sample):
            subprocess.run(["ffmpeg", "-nostdin", "-loglevel", "error", *sample[1].split(), os.path.join(media, sample[0])],
                           check=True)

        with ThreadPoolExecutor(4) as pool:
            list(pool.map(generate, SAMPLES.items()))
        with open(os.path.join(media, "._direct.mp4"), "wb") as f:
            f.write(b"macOS metadata")
        with open(os.path.join(media, "broken.mp4"), "wb") as f:
            f.write(b"not a video")
        os.symlink(media, os.path.join(media, "sub", "loop"))

        cls.media = media


class ServerTest(MediaTest):
    @classmethod
    def setUpClass(cls):
        super().setUpClass()
        media = cls.media
        cls.auto = Server(media, "--flat", "-n", f"Tom & <Jerry> {os.getpid()}")
        cls.addClassCleanup(cls.auto.stop)
        cls.never = Server(media, "-nt", "--flat", "--no-thumbnails")
        cls.addClassCleanup(cls.never.stop)
        cls.simple = Server(media, "-s", "--flat")
        cls.addClassCleanup(cls.simple.stop)
        cls.folders = Server(media)
        cls.addClassCleanup(cls.folders.stop)

    def tearDown(self):
        for server in (self.auto, self.never, self.simple, self.folders):
            self.assertIsNone(server.process.poll(), "server crashed:\n" + server.output()[-2000:])

    # --- Discovery

    def msearch(self, target, host="HOST", st="ST"):
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
            s.settimeout(0.7)
            s.sendto(f'M-SEARCH * HTTP/1.1\r\n{host}: 239.255.255.250:1900\r\nMAN: "ssdp:discover"\r\n'
                     f'MX: 1\r\n{st}: {target}\r\n\r\n'.encode(), ("239.255.255.250", 1900))
            replies = []
            try:
                while True:
                    data = s.recv(4096).decode(errors="replace")
                    if f":{self.auto.port}/" in data:  # Not another server on the network
                        replies.append(dict(re.findall(r"(?m)^([\w-]+): ?(.*?)\r$", data)))
            except socket.timeout:
                return replies

    def test_discovery(self):
        target = "urn:schemas-upnp-org:device:MediaServer:1"
        for host, st in (("HOST", "ST"), ("Host", "St"), ("host", "st")):
            replies = self.msearch(target, host, st)
            self.assertEqual([r["ST"] for r in replies], [target], (host, st))
        everything = self.msearch("ssdp:all")
        self.assertEqual(len({r["ST"] for r in everything}), 5)
        device = next(r["ST"] for r in everything if r["ST"].startswith("uuid:"))
        self.assertEqual([r["USN"] for r in self.msearch(device)], [device])
        self.assertEqual(self.msearch("urn:schemas-upnp-org:device:MediaRenderer:1"), [])

    def test_description(self):
        status, headers, data = self.auto.request("GET", "/description.xml")
        document = xml.dom.minidom.parseString(data)
        self.assertEqual(document.getElementsByTagName("friendlyName")[0].firstChild.data, f"Tom & <Jerry> {os.getpid()}")
        for tag in ("SCPDURL", "url"):
            for node in document.getElementsByTagName(tag):
                status, headers, data = self.auto.request("GET", node.firstChild.data)
                self.assertEqual(status, 200)
                self.assertGreater(len(data), 500)
        # Every state variable that an action refers to must be declared
        scpd = self.auto.request("GET", "/ContentDirectory.xml")[2].decode()
        declared = set(re.findall(r"<stateVariable [^>]*>\s*<name>(.*?)<", scpd))
        self.assertLessEqual(set(re.findall("<relatedStateVariable>(.*?)<", scpd)), declared)

    # --- Browsing

    def test_browse(self):
        status, listing = self.auto.browse()
        self.assertEqual(sorted(i["title"] for i in listing["items"]),
                         sorted(os.path.basename(name) for name in SAMPLES))
        self.assertEqual((listing["returned"], listing["total"]), (len(SAMPLES), len(SAMPLES)))

    def test_browse_paging(self):
        n = len(SAMPLES)
        for start, count, expected in (("0", "2", 2), (str(n - 1), "5", 1), ("50", "10", 0), ("0", "4294967295", n),
                                       ("1", "2147483647", n - 1), ("0", "99999999999999999999999", n)):
            status, listing = self.auto.browse(start=start, count=count)
            self.assertEqual((status, listing["returned"], len(listing["items"]), listing["total"]),
                             (200, expected, expected, n), (start, count))
        self.assertEqual(self.auto.browse(start="-1")[0], 500)

    def test_browse_metadata(self):
        self.assertEqual([f["id"] for f in self.auto.browse("0", "BrowseMetadata")[1]["folders"]], ["0"])
        for item in self.auto.browse()[1]["items"]:
            self.assertEqual(self.auto.browse(item["id"], "BrowseMetadata")[1]["items"], [item])
        for unknown in ("99", "abc"):
            self.assertEqual(self.auto.browse(unknown)[0], 500)

    def test_browse_sorted(self):
        titles = [i["title"] for i in self.auto.browse(sort="+dc:title")[1]["items"]]
        self.assertEqual(titles, sorted(titles, key=lambda t: [int(part) if part.isdigit() else part.lower()
                                                               for part in re.split(r"(\d+)", t)]))
        self.assertEqual([i["title"] for i in self.auto.browse(sort="-dc:title")[1]["items"]], titles[::-1])

    def test_search(self):
        def search(criteria):
            return parse_listing(self.auto.soap("Search", f"<ContainerID>0</ContainerID><SearchCriteria>"
                                                f"{html.escape(criteria)}</SearchCriteria>")[1])["returned"]
        self.assertEqual(search('upnp:class derivedfrom "object.item.videoItem"'), len(SAMPLES))
        self.assertEqual(search('upnp:class derivedfrom "object.item.audioItem"'), 0)
        self.assertEqual(search('dc:title contains "XVID"'), 1)

    def test_old_device_syntax(self):
        # Typed arguments and no SOAPACTION header
        expected = self.auto.browse()[1]["items"][0]["id"]
        status, data = self.auto.soap("Browse", f'<ObjectID xmlns:dt="urn:x" dt:dt="string">{expected}</ObjectID>'
                                      '<BrowseFlag dt:dt="string" xmlns:dt="urn:x">BrowseMetadata</BrowseFlag>', header=False)
        self.assertEqual([i["id"] for i in parse_listing(data)["items"]], [expected])

    def test_folders(self):
        root = self.folders.browse()[1]
        self.assertEqual([(f["title"], f["parent"], f["children"]) for f in root["folders"]],
                         [("Series & more", "0", 2), ("sub", "0", 1)])
        self.assertEqual(len(root["items"]), len([name for name in SAMPLES if "/" not in name]))
        self.assertEqual(root["total"], len(root["folders"]) + len(root["items"]))
        series = root["folders"][0]
        self.assertEqual(self.folders.browse(series["id"], "BrowseMetadata")[1]["folders"], [series])
        seasons = self.folders.browse(series["id"])[1]["folders"]
        self.assertEqual([(f["title"], f["parent"]) for f in seasons], [("Season 2", series["id"]), ("Season 10", series["id"])])
        episodes = self.folders.browse(seasons[0]["id"])[1]["items"]
        self.assertEqual([(i["title"], i["parent"]) for i in episodes],
                         [("Episode 2.mp4", seasons[0]["id"]), ("Episode 11.mp4", seasons[0]["id"])])
        # Pages can start in the folders and end in the videos
        page = self.folders.browse(start="1", count="2")[1]
        self.assertEqual((page["folders"], page["items"]), (root["folders"][1:], root["items"][:1]))
        # Search covers subfolders, but not other folders
        found = parse_listing(self.folders.soap("Search", f"<ContainerID>{series['id']}</ContainerID>"
                                                "<SearchCriteria>*</SearchCriteria>")[1])
        self.assertEqual(len(found["items"]), 3)

    def test_thumbnails(self):
        for item in self.auto.browse()[1]["items"]:
            self.assertEqual(len(item["pictures"]), 2)
            for url, max_width, max_height in zip(item["pictures"], (640, 160), (480, 160)):
                status, headers, data = self.auto.request("GET", url)
                self.assertEqual((status, headers["content-type"]), (200, "image/jpeg"))
                self.assertIn("contentfeatures.dlna.org", headers, item["title"])  # Missing on the replacement icon
                self.assertEqual(data[:2], b"\xff\xd8")
                picture = probe(data)[1]
                self.assertEqual((picture["codec_name"], picture["profile"]), ("mjpeg", "Baseline"))
                self.assertTrue(0 < picture["width"] <= max_width and 0 < picture["height"] <= max_height)
        self.assertEqual(self.auto.request("GET", "/thumb/5.jpg")[0], 404)
        self.assertEqual(self.never.browse()[1]["items"][0]["pictures"], ["/icon-120.jpg"])
        cache = os.listdir(os.path.join(self.directory.name, "cache", "SlimDLNA"))
        self.assertTrue(cache and not [name for name in cache if "tmp" in name and str(self.auto.process.pid) in name])

    def test_other_actions(self):
        for action in ("GetSearchCapabilities", "GetSortCapabilities", "GetSystemUpdateID", "X_GetFeatureList"):
            self.assertEqual(self.auto.soap(action)[0], 200)
        for action in ("GetProtocolInfo", "GetCurrentConnectionIDs", "GetCurrentConnectionInfo"):
            self.assertEqual(self.auto.soap(action, service="ConnectionManager")[0], 200)
        for service in ("ContentDirectory", "ConnectionManager"):
            status, data = self.auto.soap("Nonsense", service=service)
            self.assertEqual(status, 500)
            self.assertIn("<errorCode>401</errorCode>", data)

    # --- Playing original files

    def test_direct_play(self):
        for title, profile in (("direct.mp4", "AVC_MP4_MP_SD_AAC_MULT5"), ("dvd.mpg", "MPEG_PS_PAL")):
            with open(os.path.join(self.media, title), "rb") as f:
                content = f.read()
            item = self.auto.item(title, 320 if title == "direct.mp4" else None)
            self.assertIn(profile, item["protocol"])
            self.assertEqual(int(item["size"]), len(content))
            status, headers, data = self.auto.request("GET", item["url"])
            self.assertEqual((status, data == content), (200, True))
            self.assertEqual(headers["contentfeatures.dlna.org"], item["protocol"].split(":", 3)[3])

    def test_ranges(self):
        item = self.auto.item("dvd.mpg")
        content = self.auto.request("GET", item["url"])[2]
        n = len(content)
        for value, first, last in (("bytes=0-", 0, n - 1), ("bytes=100-199", 100, 199), ("bytes=-500", n - 500, n - 1),
                                   (f"bytes={n - 10}-{n + 1000}", n - 10, n - 1)):
            status, headers, data = self.auto.request("GET", item["url"], headers={"Range": value})
            self.assertEqual((status, data == content[first:last + 1]), (206, True), value)
            self.assertEqual(headers["content-range"], f"bytes {first}-{last}/{n}")
        status, headers, _ = self.auto.request("GET", item["url"], headers={"Range": f"bytes={n}-"})
        self.assertEqual((status, headers["content-range"]), (416, f"bytes */{n}"))
        for ignored in ("bytes=x-y", "bytes=99999999999999999999999-", "bytes=0-1,5-6", "items=1-2"):
            self.assertEqual(self.auto.request("GET", item["url"], headers={"Range": ignored})[0], 200, ignored)

    def test_same_name_in_two_folders(self):
        for width in (320, 160):
            data = self.auto.request("GET", self.auto.item("direct.mp4", width)["url"])[2]
            path = os.path.join(self.directory.name, f"{width}.mp4")
            with open(path, "wb") as f:
                f.write(data)
            out = subprocess.check_output(["ffprobe", "-v", "error", "-show_entries", "stream=width", "-of", "csv=p=0", path])
            self.assertIn(str(width), out.decode())

    def test_never_transcode(self):
        for item in self.never.browse()[1]["items"]:
            status, headers, data = self.never.request("GET", item["url"])
            self.assertEqual((status, len(data)), (200, int(item["size"])))
        self.assertNotIn("DLNA.ORG_PN", self.never.item("xvid.avi")["protocol"])

    def test_head(self):
        for item in self.auto.browse()[1]["items"]:
            status, headers, data = self.auto.request("HEAD", item["url"])
            self.assertEqual((status, data), (200, b""))
            self.assertEqual(headers["content-type"], item["protocol"].split(":")[2])
            self.assertEqual(headers.get("content-length", ""), item["size"])
        self.assertEqual(self.auto.request("HEAD", "/description.xml")[0], 200)

    # --- Playing converted files

    def test_transcode(self):
        for title, width, height in ((ODD_NAME, 320, 240), ("xvid.avi", 320, 240), ("odd.mkv", 320, 240),
                                     ("hdr4k.mp4", 1920, 1080)):
            item = self.auto.item(title)
            self.assertEqual((item["resolution"], item["size"]), (f"{width}x{height}", ""))
            status, headers, data = self.auto.request("GET", item["url"])  # Returns only if the stream ends
            self.assertEqual((status, headers["content-type"]), (200, "video/mpeg"), title)
            self.assertNotIn("transfer-encoding", headers)
            self.assertEqual(headers["connection"].lower(), "close")
            container, picture, sound = probe(data)
            self.assertEqual((container, picture["codec_name"], picture["profile"], picture["pix_fmt"]),
                             ("mpegts", "h264", "Main", "yuv420p"), title)
            self.assertEqual((picture["width"], picture["height"]), (width, height))
            numerator, denominator = map(int, picture["avg_frame_rate"].split("/"))
            self.assertLess(numerator / denominator, 31)
            if title == ODD_NAME:
                self.assertEqual((sound["codec_name"], sound["channels"]), ("ac3", 2))

    def test_time_seek(self):
        item = self.auto.item("xvid.avi")
        self.assertIn("DLNA.ORG_OP=10", item["protocol"])
        full = len(self.auto.request("GET", item["url"])[2])
        for value in ("npt=3.0-", "npt=0:00:03.000-"):
            status, headers, data = self.auto.request("GET", item["url"], headers={"TimeSeekRange.dlna.org": value})
            self.assertEqual((status, headers["timeseekrange.dlna.org"]), (200, "npt=3.000-4.000/4.000"))
            self.assertLess(len(data), full * 0.6)
        for value, expected in (("npt=100-", 416), ("npt=nan-", 400), ("garbage", 400)):
            self.assertEqual(self.auto.request("GET", item["url"], headers={"TimeSeekRange.dlna.org": value})[0], expected)
        self.assertEqual(self.auto.request("GET", self.auto.item("dvd.mpg")["url"],
                                           headers={"TimeSeekRange.dlna.org": "npt=1-"})[0], 406)

    def test_browse_while_playing(self):
        # A TV that has paused: connected, but not reading
        url = self.auto.item("hdr4k.mp4")["url"]
        sockets = []
        for _ in range(3):
            s = socket.create_connection(("127.0.0.1", self.auto.port), 5)
            s.sendall(f"GET {url} HTTP/1.1\r\nHost: x\r\n\r\n".encode())
            sockets.append(s)
        started = time.time()
        self.assertEqual(self.auto.browse()[0], 200)
        self.assertLess(time.time() - started, 2)
        for s in sockets:
            s.close()

    def test_simple_mode(self):
        for item in self.simple.browse()[1]["items"]:
            self.assertRegex(item["protocol"], r"^http-get:\*:video/[\w-]+:\*$")
            headers = self.simple.request("HEAD", item["url"])[1]
            self.assertNotIn("contentfeatures.dlna.org", headers)

    # --- Events

    def test_events(self):
        with socket.create_server(("127.0.0.1", 0)) as listener:
            listener.settimeout(5)
            received = []

            def accept():
                connection, _ = listener.accept()
                connection.settimeout(5)
                data = b""
                while b"</e:propertyset>" not in data:
                    data += connection.recv(4096)
                received.append(data.decode())
                connection.sendall(b"HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n")
                connection.close()

            thread = threading.Thread(target=accept)
            thread.start()
            url = "/event/ContentDirectory"
            status, headers, _ = self.auto.request("SUBSCRIBE", url, headers={
                "CALLBACK": f"<http://127.0.0.1:{listener.getsockname()[1]}/cb>", "NT": "upnp:event"})
            thread.join()
        self.assertEqual(status, 200)
        self.assertIn(headers["sid"], received[0])
        self.assertIn("NOTIFY /cb ", received[0])
        self.assertEqual(self.auto.request("SUBSCRIBE", url, headers={"SID": headers["sid"]})[0], 200)
        self.assertEqual(self.auto.request("UNSUBSCRIBE", url, headers={"SID": headers["sid"]})[0], 200)
        self.assertEqual(self.auto.request("SUBSCRIBE", url, headers={"SID": headers["sid"]})[0], 412)
        for callback in ("<http://192.0.2.1:80/>", "<http://127.0.0.1.example.com/>", "<http://127.0.0.1:99999/>", "<", ""):
            self.assertEqual(self.auto.request("SUBSCRIBE", url, headers={"CALLBACK": callback})[0], 412, callback)

    # --- Process

    def test_restart_and_shutdown(self):
        name = f"Test {os.getpid()} restart"
        first = Server(self.media, "-t", "-n", name)
        self.addCleanup(first.kill)
        uuid = re.search("uuid:([^<]*)", first.request("GET", "/description.xml")[2].decode()).group(1)
        self.assertRegex(uuid, "^[0-9a-f]{8}-[0-9a-f]{4}-5[0-9a-f]{3}-[89ab][0-9a-f]{3}-[0-9a-f]{12}$")
        item = first.item("direct.mp4", 320)
        self.assertTrue(item["url"].endswith(".ts"))  # -t converts compatible files too
        # Must stop quickly in the middle of a transcode
        s = socket.create_connection(("127.0.0.1", first.port), 5)
        s.sendall(f"GET {first.item('hdr4k.mp4')['url']} HTTP/1.1\r\nHost: x\r\n\r\n".encode())
        time.sleep(0.3)
        self.assertEqual(first.stop(), 0)
        s.close()
        second = Server(self.media, "-n", name, port=first.port)
        self.addCleanup(second.kill)
        self.assertIn(uuid, second.request("GET", "/description.xml")[2].decode())
        self.assertEqual(second.stop(), 0)

    def test_command_line(self):
        for arguments in (["--path", "/tmp"], ["-n"], ["-p", "0"], ["-p", "x"], ["-m", "0"], ["a", "b"], ["--web", "8200"], ["-w", "99999"]):
            self.assertEqual(subprocess.run([BINARY, *arguments], capture_output=True, timeout=10).returncode, 1, arguments)
        for argument in ("--help", "-h", "-a", "--version"):
            result = subprocess.run([BINARY, argument], capture_output=True, timeout=10)
            self.assertEqual(result.returncode, 0)
            self.assertIn(b"SlimDLNA", result.stdout)
            self.assertNotIn(b"\033", result.stdout)  # No colors in files and pipes


class PanelTest(MediaTest):
    def test_control_panel(self):
        panel = Panel(self.media)
        self.addCleanup(panel.close)
        panel.wait("● running")
        panel.wait(f"Videos       {len(SAMPLES)} in 5 folders")
        self.assertEqual(len(panel.screen), 30)

        def browse():
            return parse_listing(panel.server.soap("Browse", "<ObjectID>0</ObjectID><BrowseFlag>BrowseDirectChildren</BrowseFlag>")[1])

        self.assertEqual(len(browse()["folders"]), 2)
        panel.wait("127.0.0.1")  # In the list of devices
        update = panel.server.soap("GetSystemUpdateID")[1]
        pin = re.search(r"Web .*:%d   PIN for other devices: (\d{6})" % panel.server.web_port, "\n".join(panel.screen)).group(1)
        self.assertNotIn(pin, json.dumps(panel.server.web("GET", "/api/log")[2]))
        panel.press("f", "Showing one list")
        self.assertEqual(browse()["folders"], [])
        self.assertNotEqual(panel.server.soap("GetSystemUpdateID")[1], update)
        # The web interface controls the same settings
        self.assertEqual(panel.server.web("GET", "/api/status")[2]["folders"], False)
        panel.server.web("POST", "/api/level", "3")
        panel.wait("log -vvv")
        panel.server.web("POST", "/api/level", "0")
        panel.press("s", "Simple mode on")
        self.assertTrue(browse()["items"][0]["protocol"].endswith(":*"))
        panel.press("s", "Simple mode off")
        panel.press("t", "Converting: always")
        self.assertTrue(all(i["url"].endswith(".ts") for i in browse()["items"]))
        panel.press("tt", "Converting: automatic")

        panel.press("2", "TV gets")
        panel.wait("converted")
        panel.wait("repackaged")
        # The log level can be changed at any time. Devices cannot control the terminal
        panel.press("3", "● live")
        panel.server.request("GET", "/not-shown")
        panel.press("v", "Log level: requests")
        panel.server.request("GET", "/shown%1b%5d0;title")
        panel.wait("/shown?]0;title")
        self.assertNotIn("/not-shown", "\n".join(panel.screen))
        panel.press("vvv", "Log level: important")

        # Rescan finds a new file, and the ID of an existing video stays the same
        before = {i["title"]: i["id"] for i in browse()["items"]}
        added = os.path.join(self.directory.name, "panel media", "new.mp4")
        shutil.copy(os.path.join(self.media, "direct.mp4"), added)
        with open(added, "ab") as f:
            f.truncate(50_000_000)  # Too large to disappear in network buffers before "q" is pressed
        panel.press("1r", f"Videos       {len(SAMPLES) + 1} in")
        after = {i["title"]: i["id"] for i in browse()["items"]}
        self.assertEqual(before.items() - after.items(), set())
        self.assertIn("new.mp4", after)

        # Quitting while a video plays needs a confirmation
        url = next(i["url"] for i in browse()["items"] if i["title"] == "new.mp4")
        with socket.socket() as s:
            s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4096)
            s.connect(("127.0.0.1", panel.server.port))
            s.sendall(f"GET {url} HTTP/1.1\r\nHost: x\r\n\r\n".encode())
            panel.wait("▶ new.mp4")
            panel.press("q", "1 video is playing")
            panel.press("q")
            self.assertEqual(panel.process.wait(10), 0)
        self.assertTrue(panel.output.rstrip().endswith(b"Goodbye!\x1b[0m"))
        self.assertIn(b"\x1b[?1049l", panel.output)  # Normal screen restored

    def test_control_panel_sizes(self):
        panel = Panel(self.media)
        self.addCleanup(panel.close)
        for rows, columns in ((5, 20), (10, 40), (24, 80), (60, 250)):
            panel.resize(rows, columns)
            for key in "123?":
                panel.press(key)
                time.sleep(0.05)
            if rows > 5:
                panel.wait("▶ SlimDLNA", rows)
        os.kill(panel.process.pid, signal.SIGINT)
        self.assertEqual(panel.process.wait(10), 0)


class WebTest(MediaTest):
    @classmethod
    def setUpClass(cls):
        super().setUpClass()
        with open(os.path.join(cls.media, "direct.mp4"), "ab") as f:
            f.truncate(50_000_000)  # Too large to disappear in network buffers in test_streams
        cls.server = Server(cls.media, "-n", f"Web \"{os.getpid()}\" <b>")
        cls.addClassCleanup(cls.server.stop)
        cls.pin = cls.server.wait_for_output(r"PIN for changes from other devices: (\d{6})\n").group(1)
        # Both ends of a connection have different addresses here, like for another device
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
            try:
                s.connect(("192.0.2.1", 9))  # Sends nothing, only selects the network
                cls.other = s.getsockname()[0]
                cls.server.web("GET", "/api/status", source=cls.other)
            except OSError:
                cls.other = None

    def status(self, **options):
        return self.server.web("GET", "/api/status", **options)[2]

    def test_page(self):
        for url, kind in (("/", "text/html"), ("/app.js", "text/javascript"), ("/app.css", "text/css"), ("/icon-120.png", "image/png")):
            status, headers, data = self.server.web("GET", url)
            self.assertEqual(status, 200)
            self.assertTrue(headers["content-type"].startswith(kind))
            self.assertIn("default-src 'none'", headers["content-security-policy"])
        self.assertEqual(self.server.web("GET", "/../src/main.cpp")[0], 404)
        self.assertEqual(self.server.web("PUT", "/api/status")[0], 405)

    def test_status_and_videos(self):
        status = self.status()
        self.assertEqual(status["name"], f"Web \"{os.getpid()}\" <b>")
        self.assertEqual((status["videos"], status["mayChange"]), (len(SAMPLES), True))
        videos = self.server.web("GET", "/api/videos")[2]
        self.assertEqual(sorted(v["name"] for v in videos), sorted(name.split("/")[-1] for name in SAMPLES))
        gets = {v["name"]: v["gets"] for v in videos if not v["folder"]}
        self.assertEqual((gets["dvd.mpg"], gets[ODD_NAME], gets["xvid.avi"]), ("original", "repackaged", "converted"))
        for _ in range(100):
            videos = self.server.web("GET", "/api/videos")[2]
            if all(v["preview"] == "ready" for v in videos):
                break
            time.sleep(0.1)
        status, headers, data = self.server.web("GET", f"/thumb/{videos[0]['id']}")
        self.assertEqual((status, headers["content-type"], data[:2]), (200, "image/jpeg", b"\xff\xd8"))
        self.assertEqual(self.server.web("GET", "/thumb/5")[0], 404)

    def test_streams(self):
        url = self.server.browse()[1]["items"]
        url = next(i["url"] for i in url if i["title"] == "direct.mp4")
        with socket.socket() as s:
            s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4096)
            s.connect(("127.0.0.1", self.server.port))
            s.sendall(f"GET {url} HTTP/1.1\r\nHost: x\r\n\r\n".encode())
            s.recv(1000)
            stream = self.status()["streams"][0]
            self.assertEqual((stream["title"], stream["mode"]), ("direct.mp4", "original"))
            self.assertGreater(stream["size"], 0)

    def test_changes(self):
        update = self.status()["update"]
        for url, value, key, expected in (("convert", "always", "convert", "always"), ("simple", "on", "simple", True),
                                          ("folders", "off", "folders", False), ("level", "3", "level", 3)):
            self.assertEqual(self.server.web("POST", f"/api/{url}", value)[0], 200)
            self.assertEqual(self.status()[key], expected)
        self.assertGreater(self.status()["update"], update)
        listing = self.server.browse()[1]
        self.assertEqual(listing["folders"], [])
        self.assertTrue(all(i["url"].endswith(".ts") and i["protocol"].endswith(":*") for i in listing["items"]))
        for url, value in (("convert", "auto"), ("simple", "off"), ("folders", "on"), ("level", "2")):
            self.server.web("POST", f"/api/{url}", value)
        for url, value in (("convert", "x"), ("level", "4"), ("level", ""), ("simple", "1"), ("nothing", "")):
            self.assertEqual(self.server.web("POST", f"/api/{url}", value)[0], 404)
        self.assertEqual(self.server.web("POST", "/api/rescan")[0], 200)
        for _ in range(50):
            if not self.status()["scanning"]:
                break
            time.sleep(0.1)
        self.assertEqual(self.status()["videos"], len(SAMPLES))

    def test_log(self):
        # Only requests, so that the announcements of the server do not get in between
        self.server.web("POST", "/api/level", "1")
        self.addCleanup(self.server.web, "POST", "/api/level", "2")
        log = self.server.web("GET", "/api/log")[2]
        self.assertEqual(log["next"] - log["first"], len(log["lines"]))
        self.assertNotIn(self.pin, json.dumps(log))  # Everybody in the network can read the log
        self.assertEqual(self.server.web("GET", f"/api/log?from={log['next']}")[2]["lines"], [])
        self.server.request("GET", "/for-the-log")
        new = self.server.web("GET", f"/api/log?from={log['next']}")[2]
        self.assertIn("/for-the-log", "".join(new["lines"]))
        self.assertEqual(new["next"], log["next"] + len(new["lines"]))
        self.server.web("POST", "/api/log/clear")
        cleared = self.server.web("GET", "/api/log")[2]
        self.assertEqual((cleared["first"], cleared["lines"]), (new["next"], []))

    def test_other_websites(self):
        # Requests that any website could make the browser of the user send
        self.assertEqual(self.server.web("POST", "/api/quit", header=False)[0], 403)
        for host in ("evil.example", "evil.example:58085", "localhost.evil.example", "x.local.evil.example", "1.2.3.4.evil.example"):
            self.assertEqual(self.server.web("GET", "/api/log", host=host)[0], 403)
        for host in ("localhost:1", "Mac.local", "192.168.1.2:58085"):
            self.assertEqual(self.server.web("GET", "/api/status", host=host)[0], 200)
        # No permission for requests across websites
        self.assertEqual([h for h in self.server.web("OPTIONS", "/api/quit")[1] if h.startswith("access-control")], [])

    def test_pin(self):
        if not self.other:
            self.skipTest("needs a network connection")
        other = {"source": self.other}
        self.assertFalse(self.status(**other)["mayChange"])
        for url in ("level", "convert", "simple", "folders", "rescan", "log/clear", "quit"):
            self.assertEqual(self.server.web("POST", f"/api/{url}", "on", **other)[0], 401)
        self.assertFalse(self.status(cookie="slimdlna=", **other)["mayChange"])

        status, headers, _ = self.server.web("POST", "/api/login", self.pin, **other)
        self.assertEqual(status, 200)
        self.assertIn("HttpOnly; SameSite=Strict", headers["set-cookie"])
        cookie = headers["set-cookie"].split(";")[0]
        self.assertTrue(self.status(cookie=cookie, **other)["mayChange"])
        self.assertEqual(self.server.web("POST", "/api/level", "2", cookie=cookie, **other)[0], 200)

        wrong = "000000" if self.pin != "000000" else "111111"
        for attempt in (wrong, "", self.pin + "0", self.pin[:5], wrong):
            self.assertEqual(self.server.web("POST", "/api/login", attempt, **other)[0], 403)
        # Now locked, even for the correct PIN. Devices that are logged in keep working
        self.assertEqual(self.server.web("POST", "/api/login", self.pin, **other)[0], 429)
        self.assertTrue(self.status(cookie=cookie, **other)["mayChange"])

    def test_port_in_use_and_quit(self):
        with socket.socket() as s:
            s.bind(("0.0.0.0", 0))
            s.listen()
            server = Server(self.media, "--web", str(s.getsockname()[1]))
            self.addCleanup(server.kill)
            self.assertEqual(server.request("GET", "/description.xml")[0], 200)  # Works for TVs
            server.wait_for_output("No web interface")
            self.assertEqual(server.stop(), 0)
        server = Server(self.media, "--no-web")
        self.addCleanup(server.kill)
        self.assertRaises(OSError, server.web, "GET", "/")
        self.assertEqual(server.stop(), 0)
        server = Server(self.media)
        self.addCleanup(server.kill)
        for _ in range(50):
            try:
                self.assertEqual(server.web("POST", "/api/quit")[0], 200)
                break
            except ConnectionRefusedError:
                time.sleep(0.1)
        self.assertEqual(server.process.wait(10), 0)


if __name__ == "__main__":
    unittest.main()
