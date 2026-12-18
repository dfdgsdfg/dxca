#!/usr/bin/env python3
"""Reference AF_UNIX DTTS v1 companion bridge forwarding SAPI TTS through an optional LLM hook to OpenAI-compatible /v1/audio/speech."""

from __future__ import annotations

import argparse
import io
import json
import os
import signal
import socket
import struct
import sys
import urllib.error
import urllib.request
import wave
from pathlib import Path
from typing import Any

DTTS_MAGIC = 0x53545444  # "DTTS" little-endian
DTTS_VERSION = 1
OP_ENUM_VOICES = 1
OP_SYNTHESIZE = 2

REQ_HDR_STRUCT = struct.Struct("<IHHiiIII")
RESP_HDR_STRUCT = struct.Struct("<IHHiii")  # magic, ver(u16), channels(u16), status(i32), sr(u32), payloadBytes(u32) -> 20B
# Wait check exact packing: "<IHHiiI" = 4+2+2+4+4+4 = 20 bytes! Fix unpack struct format:
RESP_STRUCT = struct.Struct("<IHHiII")


def _recv_exact(conn: socket.socket, n: int) -> bytes:
    buf = bytearray()
    while len(buf) < n:
        chunk = conn.recv(n - len(buf))
        if not chunk:
            raise EOFError("unexpected EOF on AF_UNIX socket")
        buf.extend(chunk)
    return bytes(buf)


def _rewrite_with_llm(
    text: str,
    llm_endpoint: str,
    llm_model: str,
    translate_to: str,
    system_prompt: str,
    api_key: str,
    timeout_s: float,
) -> str:
    if not llm_endpoint or not text.strip():
        return text
    prompt = system_prompt.strip()
    if not prompt:
        if translate_to:
            prompt = (
                f"Translate the following spoken narration cleanly into {translate_to}. "
                "Output only the spoken words without markdown or commentary."
            )
        else:
            prompt = (
                "Rewrite the following utterance clearly for natural speech output. "
                "Output only the spoken words."
            )
    payload = {
        "model": llm_model,
        "messages": [
            {"role": "system", "content": prompt},
            {"role": "user", "content": text},
        ],
        "temperature": 0.2,
    }
    headers = {"Content-Type": "application/json"}
    if api_key:
        headers["Authorization"] = f"Bearer {api_key}"
    req = urllib.request.Request(
        llm_endpoint,
        data=json.dumps(payload).encode("utf-8"),
        headers=headers,
        method="POST",
    )
    try:
        with urllib.request.urlopen(req, timeout=timeout_s) as resp:
            data = json.loads(resp.read().decode("utf-8", errors="replace"))
        choices = data.get("choices") or []
        if choices:
            msg = (choices[0].get("message") or {}).get("content", "")
            cleaned = msg.strip()
            if cleaned:
                return cleaned
    except Exception as exc:  # noqa: BLE001
        print(f"[dxca-tts-bridge] LLM hook failed ({exc}); using original text", file=sys.stderr)
    return text


def _decode_audio_to_s16le(
    audio_bytes: bytes,
    response_format: str,
    pcm_sample_rate: int,
    pcm_channels: int,
) -> tuple[int, int, bytes]:
    if response_format == "wav" or audio_bytes[:4] == b"RIFF":
        with wave.open(io.BytesIO(audio_bytes), "rb") as wf:
            ch = wf.getnchannels()
            sw = wf.getsampwidth()
            sr = wf.getframerate()
            frames = wf.readframes(wf.getnframes())
        if sw != 2:
            raise ValueError(f"unsupported WAV sample width {sw} bytes (expected 16-bit PCM)")
        return sr, ch, frames
    return pcm_sample_rate, pcm_channels, audio_bytes


def _call_tts_http(
    text: str,
    voice: str,
    rate: int,
    args: argparse.Namespace,
) -> tuple[int, int, bytes]:
    speed = max(0.5, min(2.0, 1.0 + 0.08 * float(rate)))
    chosen_voice = voice or args.voice
    body: dict[str, Any] = {
        "model": args.model,
        "input": text,
        "voice": chosen_voice,
        "response_format": args.response_format,
        "speed": round(speed, 3),
    }
    headers = {"Content-Type": "application/json"}
    if args.api_key:
        headers["Authorization"] = f"Bearer {args.api_key}"
    req = urllib.request.Request(
        args.endpoint,
        data=json.dumps(body).encode("utf-8"),
        headers=headers,
        method="POST",
    )
    with urllib.request.urlopen(req, timeout=args.timeout) as resp:
        raw = resp.read()
    return _decode_audio_to_s16le(raw, args.response_format, args.pcm_rate, args.pcm_channels)


def _send_response(
    conn: socket.socket,
    status: int,
    sample_rate: int,
    channels: int,
    payload: bytes,
) -> None:
    hdr = RESP_STRUCT.pack(DTTS_MAGIC, DTTS_VERSION, max(1, channels), status, sample_rate, len(payload))
    conn.sendall(hdr + payload)


def handle_connection(conn: socket.socket, args: argparse.Namespace) -> None:
    magic, ver, op, rate, _pitch, volume, voice_bytes, text_bytes = REQ_HDR_STRUCT.unpack(
        _recv_exact(conn, REQ_HDR_STRUCT.size)
    )
    if magic != DTTS_MAGIC or ver != DTTS_VERSION or voice_bytes > 4096 or text_bytes > 262144:
        _send_response(conn, -1, 22050, 1, b"")
        return

    voice = _recv_exact(conn, voice_bytes).decode("utf-8", errors="replace") if voice_bytes else ""
    text = _recv_exact(conn, text_bytes).decode("utf-8", errors="replace") if text_bytes else ""

    if op == OP_ENUM_VOICES:
        table = f"ipc.{args.voice}\tDXCA IPC ({args.voice})\ten-US\t0\n".encode("utf-8")
        _send_response(conn, 0, 22050, 1, table)
        return

    if op != OP_SYNTHESIZE:
        _send_response(conn, -1, 22050, 1, b"")
        return

    if not text.strip():
        _send_response(conn, 0, 22050, 1, b"")
        return

    spoken_text = _rewrite_with_llm(
        text=text,
        llm_endpoint=args.llm_endpoint,
        llm_model=args.llm_model,
        translate_to=args.translate_to,
        system_prompt=args.system_prompt,
        api_key=args.llm_api_key or args.api_key,
        timeout_s=args.llm_timeout,
    )

    try:
        sr, ch, pcm = _call_tts_http(spoken_text, voice, rate, args)
        _ = volume  # Host Unix IpcTtsBackend scales volume monotonically.
        _send_response(conn, 0, sr, ch, pcm)
    except (urllib.error.URLError, TimeoutError, ValueError, OSError) as exc:
        print(f"[dxca-tts-bridge] TTS HTTP error: {exc}", file=sys.stderr)
        _send_response(conn, -1, 22050, 1, b"")


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--socket", default=os.environ.get("DXCA_TTS_IPC_SOCKET", "/tmp/dxca-tts.sock"))
    p.add_argument("--endpoint", default="http://127.0.0.1:8880/v1/audio/speech")
    p.add_argument("--model", default="kokoro")
    p.add_argument("--voice", default="af_heart")
    p.add_argument("--api-key", default=os.environ.get("OPENAI_API_KEY", ""))
    p.add_argument("--response-format", choices=("wav", "pcm"), default="wav")
    p.add_argument("--pcm-rate", type=int, default=24000)
    p.add_argument("--pcm-channels", type=int, default=1)
    p.add_argument("--timeout", type=float, default=15.0)
    p.add_argument("--llm-endpoint", default="", help="Optional OpenAI-compatible /v1/chat/completions URL")
    p.add_argument("--llm-model", default="llama3.2")
    p.add_argument("--llm-api-key", default="")
    p.add_argument("--translate-to", default="", help="Target spoken language for LLM translation hook")
    p.add_argument("--system-prompt", default="")
    p.add_argument("--llm-timeout", type=float, default=5.0)
    return p


def main(argv: list[str] | None = None) -> int:
    args = build_parser().parse_args(argv)
    sock_path = Path(args.socket)
    if sock_path.exists():
        sock_path.unlink()

    srv = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    srv.bind(str(sock_path))
    srv.listen(8)
    srv.settimeout(0.5)
    stop = False

    def _on_sig(_signum: int, _frame: Any) -> None:
        nonlocal stop
        stop = True

    signal.signal(signal.SIGINT, _on_sig)
    signal.signal(signal.SIGTERM, _on_sig)
    print(f"[dxca-tts-bridge] listening on {sock_path} -> {args.endpoint}", flush=True)

    try:
        while not stop:
            try:
                conn, _ = srv.accept()
            except socket.timeout:
                continue
            with conn:
                conn.settimeout(args.timeout + args.llm_timeout)
                try:
                    handle_connection(conn, args)
                except Exception as exc:  # noqa: BLE001
                    print(f"[dxca-tts-bridge] client error: {exc}", file=sys.stderr)
    finally:
        srv.close()
        if sock_path.exists():
            sock_path.unlink()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
