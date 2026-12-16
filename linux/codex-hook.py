#!/usr/bin/env python3
"""Send a Codex lifecycle event to the local KuroCat window."""

import json
import os
from pathlib import Path
import re
import shlex
import sys


EVENTS = {
    "UserPromptSubmit": "start",
    "Stop": "stop",
    "Interrupt": "interrupt",
    "SessionEnd": "close",
}


def send_windows(message):
    import ctypes
    from ctypes import wintypes

    class CopyData(ctypes.Structure):
        _fields_ = [
            ("dwData", ctypes.c_size_t),
            ("cbData", wintypes.DWORD),
            ("lpData", wintypes.LPVOID),
        ]

    user32 = ctypes.WinDLL("user32")
    find_window = user32.FindWindowW
    find_window.argtypes = (wintypes.LPCWSTR, wintypes.LPCWSTR)
    find_window.restype = wintypes.HWND
    window = find_window("KuroCatOverlayWindowClass", "KuroCat")
    if not window:
        return

    send_message = user32.SendMessageTimeoutW
    send_message.argtypes = (
        wintypes.HWND, wintypes.UINT, wintypes.WPARAM, ctypes.POINTER(CopyData),
        wintypes.UINT, wintypes.UINT, ctypes.POINTER(ctypes.c_size_t),
    )
    send_message.restype = wintypes.LPARAM
    buffer = ctypes.create_string_buffer(message)
    data = CopyData(0x4B434F44, len(message), ctypes.cast(buffer, wintypes.LPVOID))
    result = ctypes.c_size_t()
    # WM_COPYDATA, SMTO_ABORTIFHUNG
    send_message(window, 0x004A, 0, ctypes.byref(data), 0x0002, 200, ctypes.byref(result))


def send_linux(message):
    import socket

    runtime = os.environ.get("XDG_RUNTIME_DIR") or os.environ.get("XDG_CACHE_HOME") or Path.home() / ".cache"
    path = Path(runtime) / "kurocat-codex.sock"
    with socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM) as client:
        client.setblocking(False)
        client.sendto(message, str(path))


def send_event(payload):
    if not isinstance(payload, dict):
        return
    event_name = payload.get("hook_event_name")
    if not isinstance(event_name, str) or event_name not in EVENTS:
        return
    event = EVENTS[event_name]
    session = payload.get("session_id")
    turn = payload.get("turn_id")
    identifier = r"[A-Za-z0-9_.-]{1,100}"
    if not isinstance(session, str) or not re.fullmatch(identifier, session):
        return
    if event != "close" and (not isinstance(turn, str) or not re.fullmatch(identifier, turn)):
        return
    key = session if event == "close" else f"{session}:{turn}"
    message = f"{event} {key}".encode("ascii")
    if sys.platform == "win32":
        send_windows(message)
    elif sys.platform.startswith("linux"):
        send_linux(message)


def hook_config(paths, windows):
    if windows:
        command = "& " + " ".join("'" + path.replace("'", "''") + "'" for path in paths)
    else:
        command = " ".join(shlex.quote(path) for path in paths)
    hooks = {}
    for event in EVENTS:
        # Codex limits Interrupt and SessionEnd to three seconds.
        timeout = 5 if windows else 1
        if event in ("Interrupt", "SessionEnd"):
            timeout = min(timeout, 3)
        handler = {"type": "command", "command": command, "timeout": timeout}
        hooks[event] = [{"hooks": [handler]}]
    return {"hooks": hooks}


def main():
    if sys.argv[1:] == ["--config"]:
        paths = (sys.executable, str(Path(__file__).resolve()))
        print(json.dumps(hook_config(paths, sys.platform == "win32"), indent=2))
        return

    try:
        send_event(json.load(sys.stdin.buffer))
    except (OSError, ValueError):
        # A missing window, a full socket or invalid input should never block Codex.
        pass
    print("{}")


if __name__ == "__main__":
    main()
