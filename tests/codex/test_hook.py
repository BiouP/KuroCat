import ctypes
import io
import json
import os
from pathlib import Path
import runpy
import shlex
import socket
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import Mock, patch

SCRIPT = Path(__file__).resolve().parents[2] / "linux" / "codex-hook.py"
hook = runpy.run_path(str(SCRIPT))


class HookTests(unittest.TestCase):
    def test_config(self):
        paths = ["C:/Program Files/python.exe", "C:/l'été/codex-hook.py"]
        for windows in (True, False):
            config = hook["hook_config"](paths, windows)["hooks"]
            self.assertEqual(set(config), {"UserPromptSubmit", "Interrupt", "SessionEnd", "Stop"})
            for name, entries in config.items():
                handler = entries[0]["hooks"][0]
                self.assertEqual(handler["type"], "command")
                if windows:
                    self.assertEqual(handler["command"], "& 'C:/Program Files/python.exe' 'C:/l''été/codex-hook.py'")
                    self.assertEqual(handler["timeout"], 3 if name in ("Interrupt", "SessionEnd") else 5)
                else:
                    self.assertEqual(shlex.split(handler["command"]), paths)
                    self.assertEqual(handler["timeout"], 1)

    def test_reject_invalid_ids(self):
        send = hook["send_event"]
        output = Mock()
        with patch.dict(send.__globals__, send_windows=output, send_linux=output):
            for value in (None, False, [], 0, {}, "", "a:b", "a b", "a\n", "é", "x" * 101):
                for field in ("session_id", "turn_id"):
                    payload = dict(hook_event_name="UserPromptSubmit", session_id="s", turn_id="t")
                    payload[field] = value
                    send(payload)
            send({"hook_event_name": "Stop", "session_id": "s"})
            send({"hook_event_name": "SessionEnd"})
            send({"hook_event_name": "Unknown", "session_id": "s", "turn_id": "t"})
            send([])
        output.assert_not_called()

    def test_windows_transport(self):
        user32 = Mock()
        user32.FindWindowW.return_value = 123
        received = []

        def capture(hwnd, msg, sender, ptr, flags, timeout, result):
            data = ptr._obj
            self.assertEqual((hwnd, msg, data.dwData, timeout), (123, 0x004A, 0x4B434F44, 200))
            received.append(ctypes.string_at(data.lpData, data.cbData))

        user32.SendMessageTimeoutW.side_effect = capture
        with patch.object(ctypes, "WinDLL", return_value=user32, create=True):
            hook["send_windows"](b"start s:t")
            user32.FindWindowW.return_value = 0
            hook["send_windows"](b"stop s:t")
        self.assertEqual(received, [b"start s:t"])

    @unittest.skipUnless(sys.platform.startswith("linux"), "Linux socket")
    def test_linux_socket(self):
        with tempfile.TemporaryDirectory() as runtime, socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM) as receiver:
            receiver.settimeout(2)
            receiver.bind(str(Path(runtime) / "kurocat-codex.sock"))
            for name, expected in (("UserPromptSubmit", b"start s:t"), ("Stop", b"stop s:t"),
                                   ("Interrupt", b"interrupt s:t"), ("SessionEnd", b"close s")):
                payload = dict(hook_event_name=name, session_id="s", prompt="privé", transcript_path="/private")
                if name != "SessionEnd":
                    payload["turn_id"] = "t"
                response = subprocess.check_output(
                    [sys.executable, str(SCRIPT)], input=json.dumps(payload).encode(),
                    env=dict(os.environ, XDG_RUNTIME_DIR=runtime), timeout=5)
                self.assertEqual(json.loads(response), {})
                self.assertEqual(receiver.recv(256), expected)

    def test_invalid_input_and_unavailable_app(self):
        main = hook["main"]
        unavailable = Mock(side_effect=OSError)
        with patch.dict(main.__globals__, send_linux=unavailable, send_windows=unavailable):
            for data in (b"{", b'{"hook_event_name":"Stop","session_id":"s","turn_id":"t"}'):
                with patch.object(sys, "stdin", io.TextIOWrapper(io.BytesIO(data))), \
                     patch.object(sys, "stdout", io.StringIO()) as output:
                    main()
                    self.assertEqual(json.loads(output.getvalue()), {})


if __name__ == "__main__":
    unittest.main()
