#!/usr/bin/env python3
"""Tests for scripts/tools/dxca_tts_bridge.py (AF_UNIX DTTS v1 + LLM translation hook + /v1/audio/speech)."""

from __future__ import annotations

import http.server
import io
import json
import math
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import unittest
import wave
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[3]
BRIDGE_SCRIPT = REPO_ROOT / "scripts" / "tools" / "dxca_tts_bridge.py"
DTTS_MAGIC = 0x53545444
REQ_HDR = struct.Struct("<IHHiiIII")
RESP_HDR = struct.Struct("<IHHiII")


def make_test_wav(sample_rate: int = 24000, frames: int = 2400) -> bytes:
    buf = io.BytesIO()
    with wave.open(buf, "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(sample_rate)
        samples = bytearray()
        for i in range(frames):
            val = int(12000.0 * math.sin(2.0 * math.pi * 440.0 * i / sample_rate))
            samples.extend(struct.pack("<h", val))
        wf.writeframes(bytes(samples))
    return buf.getvalue()


class MockAiState:
    def __init__(self) -> None:
        self.llm_calls = 0
        self.tts_inputs: list[str] = []
        self.fail_llm = False


def make_mock_handler(state: MockAiState) -> type[http.server.BaseHTTPRequestHandler]:
    class Handler(http.server.BaseHTTPRequestHandler):
        def do_POST(self) -> None:  # noqa: N802
            length = int(self.headers.get("Content-Length", "0"))
            body = json.loads(self.rfile.read(length).decode("utf-8"))
            if self.path == "/v1/chat/completions":
                state.llm_calls += 1
                if state.fail_llm:
                    self.send_response(503)
                    self.end_headers()
                    return
                user_msg = body["messages"][-1]["content"]
                resp = {"choices": [{"message": {"content": f"[ko] {user_msg}"}}]}
                raw = json.dumps(resp).encode("utf-8")
                self.send_response(200)
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", str(len(raw)))
                self.end_headers()
                self.wfile.write(raw)
                return

            if self.path == "/v1/audio/speech":
                state.tts_inputs.append(body["input"])
                wav = make_test_wav()
                self.send_response(200)
                self.send_header("Content-Type", "audio/wav")
                self.send_header("Content-Length", str(len(wav)))
                self.end_headers()
                self.wfile.write(wav)
                return

            self.send_response(404)
            self.end_headers()

        def log_message(self, format: str, *args: object) -> None:  # noqa: A002
            pass

    return Handler


def query_dtts(sock_path: Path, op: int, voice: str, text: str) -> tuple[int, int, int, bytes]:
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as cli:
        cli.settimeout(5.0)
        cli.connect(str(sock_path))
        v_bytes = voice.encode("utf-8")
        t_bytes = text.encode("utf-8")
        req = REQ_HDR.pack(DTTS_MAGIC, 1, op, 0, 0, 100, len(v_bytes), len(t_bytes)) + v_bytes + t_bytes
        cli.sendall(req)
        hdr = bytearray()
        while len(hdr) < RESP_HDR.size:
            chunk = cli.recv(RESP_HDR.size - len(hdr))
            if not chunk:
                raise EOFError("short header")
            hdr.extend(chunk)
        magic, ver, ch, status, sr, plen = RESP_HDR.unpack(bytes(hdr))
        assert magic == DTTS_MAGIC and ver == 1
        payload = bytearray()
        while len(payload) < plen:
            chunk = cli.recv(plen - len(payload))
            if not chunk:
                raise EOFError("short payload")
            payload.extend(chunk)
        return status, sr, ch, bytes(payload)


class TestDxcaTtsBridge(unittest.TestCase):
    def test_dtts_with_llm_hook_and_passthrough_fallback(self) -> None:
        state = MockAiState()
        httpd = http.server.ThreadingHTTPServer(("127.0.0.1", 0), make_mock_handler(state))
        port = httpd.server_address[1]
        http_thread = threading.Thread(target=httpd.serve_forever, daemon=True)
        http_thread.start()

        with tempfile.TemporaryDirectory() as tmp:
            sock_path = Path(tmp) / "bridge.sock"
            proc = subprocess.Popen(
                [
                    sys.executable,
                    str(BRIDGE_SCRIPT),
                    "--socket",
                    str(sock_path),
                    "--endpoint",
                    f"http://127.0.0.1:{port}/v1/audio/speech",
                    "--llm-endpoint",
                    f"http://127.0.0.1:{port}/v1/chat/completions",
                    "--translate-to",
                    "Korean",
                    "--voice",
                    "af_heart",
                ],
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                text=True,
            )
            try:
                for _ in range(50):
                    if sock_path.exists():
                        break
                    time.sleep(0.05)
                self.assertTrue(sock_path.exists(), "bridge unix socket did not appear")

                st_ev, _, _, voices_raw = query_dtts(sock_path, 1, "", "")
                self.assertEqual(st_ev, 0)
                self.assertIn("af_heart", voices_raw.decode("utf-8"))

                st_ok, sr, ch, pcm = query_dtts(sock_path, 2, "", "Hello player")
                self.assertEqual(st_ok, 0)
                self.assertEqual(sr, 24000)
                self.assertEqual(ch, 1)
                self.assertEqual(len(pcm), 4800)
                self.assertEqual(state.tts_inputs[-1], "[ko] Hello player")

                # LLM error must passthrough original utterance cleanly.
                state.fail_llm = True
                st_fb, _, _, pcm_fb = query_dtts(sock_path, 2, "", "Fallback raw")
                self.assertEqual(st_fb, 0)
                self.assertEqual(len(pcm_fb), 4800)
                self.assertEqual(state.tts_inputs[-1], "Fallback raw")
            finally:
                proc.terminate()
                proc.wait(timeout=5)
                httpd.shutdown()
                httpd.server_close()


if __name__ == "__main__":
    unittest.main()
