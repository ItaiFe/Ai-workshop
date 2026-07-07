#!/usr/bin/env python3
"""
bridge.py — serial-to-browser bridge for the Broken Telephone SINK (#6).

Reads the sink board's serial port, parses its `BT_JSON {...}` lines (and, as a
fallback, the human-readable `>>> SENTENCE:` line), and pushes each reception to
any connected browsers over a WebSocket. Also serves the static UI page.

Usage:
    python3 bridge.py                       # auto-detect the Nucleo serial port
    python3 bridge.py --port /dev/cu.usbmodem1103
    python3 bridge.py --port COM5 --baud 115200 --http 8000 --ws 8001

Then open http://localhost:8000 in a browser (projector-friendly).

Dependencies: pyserial, websockets  (pip install pyserial websockets)
"""

import argparse
import asyncio
import json
import sys
import threading
from functools import partial
from http.server import HTTPServer, SimpleHTTPRequestHandler
from pathlib import Path

try:
    import serial
    from serial.tools import list_ports
except ImportError:
    sys.exit("pyserial not installed. Run: pip install pyserial")

try:
    import websockets
except ImportError:
    sys.exit("websockets not installed. Run: pip install websockets")

HERE = Path(__file__).resolve().parent

# ---- shared state: connected websocket clients + the main event loop ----
clients = set()
main_loop = None  # set in main()


def auto_detect_port():
    """Pick the most likely Nucleo/ST-LINK serial port."""
    candidates = list(list_ports.comports())
    # Prefer ST-LINK / STMicro by description or usbmodem naming.
    for p in candidates:
        desc = f"{p.description} {p.manufacturer or ''}".lower()
        if "st-link" in desc or "stmicro" in desc or "stlink" in desc:
            return p.device
    for p in candidates:
        if "usbmodem" in p.device.lower() or "ttyacm" in p.device.lower():
            return p.device
    return candidates[0].device if candidates else None


def broadcast(payload: dict):
    """Thread-safe: schedule a broadcast onto the asyncio loop."""
    if main_loop is None:
        return
    msg = json.dumps(payload)
    asyncio.run_coroutine_threadsafe(_broadcast_async(msg), main_loop)


async def _broadcast_async(msg: str):
    if not clients:
        return
    dead = set()
    for ws in clients:
        try:
            await ws.send(msg)
        except Exception:
            dead.add(ws)
    clients.difference_update(dead)


def parse_line(line: str):
    """Turn one serial line into a payload dict, or None if not interesting."""
    line = line.strip()
    if not line:
        return None

    # Primary: machine-readable JSON emitted by the sink.
    if line.startswith("BT_JSON"):
        raw = line[len("BT_JSON"):].strip()
        try:
            data = json.loads(raw)
            return {
                "type": "reception",
                "sentence": data.get("sentence", ""),
                "layers": data.get("layers", []),
            }
        except json.JSONDecodeError:
            return {"type": "log", "line": f"(bad BT_JSON) {raw}"}

    # Fallback: the pretty human line, in case JSON is ever missing.
    if ">>> SENTENCE:" in line:
        sentence = line.split(">>> SENTENCE:", 1)[1].strip()
        return {"type": "reception", "sentence": sentence, "layers": []}

    # Status banner from the sink.
    if "SINK" in line or "Listening" in line:
        return {"type": "status", "line": line}

    # Everything else: forward as a log line (RSSI header, peel trace, etc.)
    return {"type": "log", "line": line}


def serial_reader(port: str, baud: int):
    """Blocking serial read loop, run in a background thread."""
    while True:
        try:
            with serial.Serial(port, baud, timeout=1) as ser:
                broadcast({"type": "status", "line": f"connected to {port} @ {baud}"})
                print(f"[bridge] reading {port} @ {baud}", flush=True)
                while True:
                    raw = ser.readline()
                    if not raw:
                        continue
                    line = raw.decode("utf-8", "replace")
                    payload = parse_line(line)
                    if payload:
                        if payload["type"] == "reception":
                            print(f"[bridge] SENTENCE: {payload['sentence']}", flush=True)
                        broadcast(payload)
        except serial.SerialException as e:
            broadcast({"type": "status", "line": f"serial error: {e} (retrying)"})
            print(f"[bridge] serial error: {e}; retrying in 2s", flush=True)
            import time
            time.sleep(2)


def mock_source():
    """Emit a fake reception periodically, for testing the UI without hardware."""
    import time
    demo = ('BT_JSON {"layers":['
            '{"id":0,"text":"Coconuts"},'
            '{"id":1,"text":"COCONUTS"},'
            '{"id":2,"text":"\\ud83e\\udd65"},'
            '{"id":3,"text":"cocos"},'
            '{"id":4,"text":"nuez"},'
            '{"id":5,"text":"KOKOSNOOT"}],'
            '"sentence":"Coconuts COCONUTS \\ud83e\\udd65 cocos nuez KOKOSNOOT"}')
    time.sleep(1.5)
    broadcast({"type": "status", "line": "connected to MOCK @ 115200"})
    while True:
        broadcast({"type": "log", "line": "--- caught frame from #5 (RSSI -41.5 dBm) ---"})
        payload = parse_line(demo)
        if payload:
            broadcast(payload)
        time.sleep(6)


async def ws_handler(ws):
    """Register a browser client until it disconnects."""
    clients.add(ws)
    await ws.send(json.dumps({"type": "status", "line": "UI connected"}))
    try:
        async for _ in ws:  # we don't expect messages from the browser
            pass
    finally:
        clients.discard(ws)


def start_http(http_port: int, ws_port: int):
    """Serve the static UI. Inject the WS port into the page via a small shim."""
    handler = partial(UIRequestHandler, ws_port=ws_port, directory=str(HERE))
    httpd = HTTPServer(("0.0.0.0", http_port), handler)
    print(f"[bridge] UI at http://localhost:{http_port}", flush=True)
    threading.Thread(target=httpd.serve_forever, daemon=True).start()


class UIRequestHandler(SimpleHTTPRequestHandler):
    def __init__(self, *args, ws_port=8001, **kwargs):
        self.ws_port = ws_port
        super().__init__(*args, **kwargs)

    def log_message(self, *args):
        pass  # quiet

    def do_GET(self):
        if self.path in ("/", "/index.html"):
            html = (HERE / "index.html").read_text(encoding="utf-8")
            html = html.replace("__WS_PORT__", str(self.ws_port))
            body = html.encode("utf-8")
            self.send_response(200)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            return
        return super().do_GET()


async def main_async(args):
    global main_loop
    main_loop = asyncio.get_running_loop()

    port = args.port or auto_detect_port()
    if not port:
        sys.exit("No serial port found. Specify one with --port.")

    start_http(args.http, args.ws)

    if args.mock:
        print("[bridge] MOCK mode — replaying a fake reception every 6s", flush=True)
        threading.Thread(target=mock_source, daemon=True).start()
    else:
        threading.Thread(target=serial_reader, args=(port, args.baud), daemon=True).start()

    async with websockets.serve(ws_handler, "0.0.0.0", args.ws):
        print(f"[bridge] WebSocket on ws://localhost:{args.ws}", flush=True)
        print(f"[bridge] Open http://localhost:{args.http} in your browser.", flush=True)
        await asyncio.Future()  # run forever


def main():
    ap = argparse.ArgumentParser(description="Broken Telephone SINK -> browser bridge")
    ap.add_argument("--port", help="serial port (auto-detect if omitted)")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--http", type=int, default=8000, help="HTTP port for the UI")
    ap.add_argument("--ws", type=int, default=8001, help="WebSocket port")
    ap.add_argument("--mock", action="store_true",
                    help="replay a fake reception instead of reading serial (UI test)")
    args = ap.parse_args()
    try:
        asyncio.run(main_async(args))
    except KeyboardInterrupt:
        print("\n[bridge] bye")


if __name__ == "__main__":
    main()
