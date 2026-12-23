#!/usr/bin/python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""On-demand virtual V4L2 camera feeder for the Acer Switch 3 IPU4 cameras.

Each v4l2loopback device (/dev/video50 front, /dev/video51 back) is kept
alive by a tiny black-frame placeholder producer so that V4L2 applications
can open and start it without the IPU4/libcamera stream being active.

Only when an application actually opens the virtual camera device does this
manager replace the placeholder with the real libcamera feed. When the last
consumer closes the device, the live feed is stopped and the placeholder is
restored, so the camera is reported as suspended and the desktop camera
indicator disappears again.
"""

import ctypes
import json
import os
import select
import signal
import struct
import subprocess
import time

CAMERAS = {
    "front": {
        "dev": "/dev/video50",
        "node": "libcamera_input.__SB_.PCI0.I2C4.CAM5",
    },
    "back": {
        "dev": "/dev/video51",
        "node": "libcamera_input.__SB_.PCI0.I2C4.CAM3",
    },
}

START_DELAY = 0.15
STOP_DELAY = 0.8

IN_ATTRIB = 0x00000004
IN_CLOSE_WRITE = 0x00000008
IN_CLOSE_NOWRITE = 0x00000010
IN_OPEN = 0x00000020
IN_DELETE_SELF = 0x00000400
IN_MOVE_SELF = 0x00000800
IN_IGNORED = 0x00008000
WATCH_MASK = (IN_OPEN | IN_CLOSE_WRITE | IN_CLOSE_NOWRITE |
              IN_ATTRIB | IN_DELETE_SELF | IN_MOVE_SELF)

IN_NONBLOCK = 0x800
IN_CLOEXEC = 0x80000

libc = ctypes.CDLL("libc.so.6", use_errno=True)
libc.inotify_init1.restype = ctypes.c_int
libc.inotify_init1.argtypes = [ctypes.c_int]
libc.inotify_add_watch.restype = ctypes.c_int
libc.inotify_add_watch.argtypes = [ctypes.c_int, ctypes.c_char_p, ctypes.c_uint32]
libc.inotify_rm_watch.restype = ctypes.c_int
libc.inotify_rm_watch.argtypes = [ctypes.c_int, ctypes.c_int]


def device_openers(dev_path):
    """Return pids that currently have dev_path open."""
    pids = set()
    try:
        procs = os.listdir("/proc")
    except OSError:
        return pids
    for entry in procs:
        if not entry.isdigit():
            continue
        fd_dir = f"/proc/{entry}/fd"
        try:
            fds = os.listdir(fd_dir)
        except OSError:
            continue
        for fd in fds:
            try:
                target = os.readlink(f"{fd_dir}/{fd}")
            except OSError:
                continue
            if target == dev_path:
                pids.add(int(entry))
                break
    return pids


def lookup_serial(want_node):
    """Resolve the current PipeWire object serial for a libcamera node."""
    try:
        out = subprocess.run(["pw-dump"], capture_output=True, text=True,
                             timeout=3)
        data = json.loads(out.stdout)
    except Exception:
        return ""
    for obj in data:
        if obj.get("type") != "PipeWire:Interface:Node":
            continue
        props = obj.get("info", {}).get("props", {})
        if props.get("node.name") == want_node:
            serial = props.get("object.serial")
            return str(serial) if serial is not None else ""
    return ""

def start_placeholder(which, cam):
    cmd = [
        "gst-launch-1.0", "-q", "-e",
        "videotestsrc", "is-live=true", "pattern=black",
        "!", "video/x-raw,format=YUY2,width=640,height=480,framerate=10/1",
        "!", "v4l2sink", f"device={cam['dev']}",
    ]
    print(f"starting {which} placeholder on {cam['dev']}", flush=True)
    return subprocess.Popen(cmd, stdin=subprocess.DEVNULL,
                            stdout=subprocess.DEVNULL,
                            stderr=subprocess.DEVNULL)


def start_live_feed(which, cam, serial):
    cmd = [
        "gst-launch-1.0", "-q", "-e",
        "pipewiresrc", f"target-object={serial}",
        "!", "videoconvert",
        "!", "videoscale",
        "!", "video/x-raw,format=YUY2,width=640,height=480",
        "!", "v4l2sink", f"device={cam['dev']}",
    ]
    print(f"starting {which} live feed on {cam['dev']} (serial {serial})",
          flush=True)
    return subprocess.Popen(cmd, stdin=subprocess.DEVNULL,
                            stdout=subprocess.DEVNULL,
                            stderr=subprocess.DEVNULL)


def terminate_proc(proc):
    if proc is None:
        return
    # Let gst-launch (-e) shut the pipeline down cleanly (EOS) so the
    # pipewiresrc consumer and the IPU4 stream stop in an orderly way.
    if proc.poll() is None:
        try:
            proc.send_signal(signal.SIGINT)
            proc.wait(timeout=2)
        except (ProcessLookupError, subprocess.TimeoutExpired):
            pass
    if proc.poll() is None:
        proc.terminate()
        try:
            proc.wait(timeout=2)
        except subprocess.TimeoutExpired:
            pass
    if proc.poll() is None:
        proc.kill()
        proc.wait()


def main():
    infd = libc.inotify_init1(IN_NONBLOCK | IN_CLOEXEC)
    if infd < 0:
        raise OSError(ctypes.get_errno(), "inotify_init1 failed")

    wd_to_cam = {}
    cam_to_wd = {}

    def add_watch(which, cam):
        old = cam_to_wd.get(which)
        if old is not None:
            libc.inotify_rm_watch(infd, old)
        wd = libc.inotify_add_watch(infd, os.fsencode(cam["dev"]), WATCH_MASK)
        if wd >= 0:
            wd_to_cam[wd] = which
            cam_to_wd[which] = wd
        else:
            cam_to_wd.pop(which, None)

    for which, cam in CAMERAS.items():
        add_watch(which, cam)

    placeholders = {}
    live_feeds = {}
    consumers = {name: False for name in CAMERAS}
    opened_since = {name: 0.0 for name in CAMERAS}
    closed_since = {name: 0.0 for name in CAMERAS}

    def refresh_consumers(which=None):
        names = [which] if which else list(CAMERAS)
        for name in names:
            cam = CAMERAS[name]
            if not os.path.exists(cam["dev"]):
                consumers[name] = False
                continue
            if cam_to_wd.get(name) is None:
                add_watch(name, cam)
            openers = device_openers(cam["dev"])
            for owned in (placeholders.get(name), live_feeds.get(name)):
                if owned is not None:
                    openers.discard(owned.pid)
            consumers[name] = bool(openers)

    running = True

    def handle_signal(_signum, _frame):
        nonlocal running
        running = False

    signal.signal(signal.SIGTERM, handle_signal)
    signal.signal(signal.SIGINT, handle_signal)

    # Start placeholders for devices that exist right now.
    for name, cam in CAMERAS.items():
        if os.path.exists(cam["dev"]):
            placeholders[name] = start_placeholder(name, cam)

    refresh_consumers()
    for name in CAMERAS:
        if consumers[name]:
            opened_since[name] = time.monotonic()

    while running:
        now = time.monotonic()
        timeout = None

        for name, cam in CAMERAS.items():
            # Detect/reap dead subprocesses.
            ph = placeholders.get(name)
            if ph is not None and ph.poll() is not None:
                placeholders.pop(name, None)
                ph = None
            lf = live_feeds.get(name)
            if lf is not None and lf.poll() is not None:
                live_feeds.pop(name, None)
                lf = None
                refresh_consumers(name)

            if not os.path.exists(cam["dev"]):
                continue
            if cam_to_wd.get(name) is None:
                add_watch(name, cam)

            if consumers[name]:
                closed_since[name] = 0.0
                if opened_since[name] == 0.0:
                    opened_since[name] = now
                if lf is None:
                    delay = START_DELAY - (now - opened_since[name])
                    timeout = delay if timeout is None else min(timeout, delay)
            else:
                opened_since[name] = 0.0
                if lf is not None:
                    if closed_since[name] == 0.0:
                        closed_since[name] = now
                    delay = STOP_DELAY - (now - closed_since[name])
                    timeout = delay if timeout is None else min(timeout, delay)
                elif ph is None:
                    # Keep a placeholder producer available so consumers can
                    # start streaming without waiting for libcamera.
                    placeholders[name] = start_placeholder(name, cam)
                    refresh_consumers(name)

        if not any(consumers[name] or live_feeds.get(name) is not None
                   or opened_since[name] or closed_since[name]
                   for name in CAMERAS):
            timeout = 1.0

        if timeout is not None and timeout < 0:
            timeout = 0.0
        try:
            ready, _, _ = select.select([infd], [], [], timeout)
        except InterruptedError:
            continue

        if ready:
            try:
                data = os.read(infd, 4096)
            except BlockingIOError:
                data = b""
            offset = 0
            touched = set()
            while offset + 16 <= len(data):
                wd, mask, _cookie, name_len = struct.unpack_from(
                    "iIII", data, offset)
                offset += 16 + name_len
                if mask & IN_IGNORED:
                    for which, saved_wd in list(cam_to_wd.items()):
                        if saved_wd == wd:
                            cam_to_wd.pop(which, None)
                            wd_to_cam.pop(wd, None)
                    continue
                which = wd_to_cam.get(wd)
                if which:
                    touched.add(which)
                if mask & (IN_DELETE_SELF | IN_MOVE_SELF):
                    for which2, saved_wd in list(cam_to_wd.items()):
                        if saved_wd == wd:
                            cam_to_wd.pop(which2, None)
                            wd_to_cam.pop(wd, None)
            for which in touched:
                if os.path.exists(CAMERAS[which]["dev"]):
                    refresh_consumers(which)
                else:
                    consumers[which] = False

        now = time.monotonic()
        for which, cam in CAMERAS.items():
            lf = live_feeds.get(which)
            if lf is not None and lf.poll() is not None:
                live_feeds.pop(which, None)
                lf = None
                refresh_consumers(which)
                if consumers[which]:
                    opened_since[which] = now

            if consumers[which]:
                if lf is None and now - opened_since[which] >= START_DELAY:
                    # Resolve PipeWire serial while the placeholder is still
                    # serving frames, then swap the producer.
                    serial = lookup_serial(cam["node"])
                    if not serial:
                        opened_since[which] = now
                        continue
                    ph = placeholders.pop(which, None)
                    terminate_proc(ph)
                    new_live = start_live_feed(which, cam, serial)
                    live_feeds[which] = new_live
                    closed_since[which] = 0.0
            else:
                if lf is not None:
                    if closed_since[which] == 0.0:
                        closed_since[which] = now
                    if now - closed_since[which] >= STOP_DELAY:
                        terminate_proc(live_feeds.pop(which, None))
                        live_feeds.pop(which, None)
                        closed_since[which] = 0.0
                        if os.path.exists(cam["dev"]):
                            placeholders[which] = start_placeholder(which, cam)
                            refresh_consumers(which)

    for proc in list(placeholders.values()) + list(live_feeds.values()):
        terminate_proc(proc)


if __name__ == "__main__":
    main()
