# Broken Telephone — Signal-Out UI

A projector-friendly browser display for **Device #6 (the sink)**. It reads the sink's
serial output, and when the final frame lands it reveals the sentence that survived the
chain — plus the layer-by-layer "onion" showing how each pair mutated the message.

![reveal](../../assets/ui-reveal.png)

## How it works

```
  #6 sink board ──serial──►  bridge.py  ──WebSocket──►  index.html (browser)
   (BT_JSON lines)          (parse+serve)              (the reveal screen)
```

- The sink prints a compact `BT_JSON {…}` line per reception (see `sink_06.ino`).
- `bridge.py` reads the serial port, parses it, serves the page, and pushes each
  reception to any connected browsers over a WebSocket.
- `index.html` renders the idle "listening" radar, then the reveal on reception.

## Prerequisites

```bash
pip install pyserial websockets
```

## Run it

```bash
cd workshop/ui
python3 bridge.py                 # auto-detects the Nucleo serial port
# or be explicit:
python3 bridge.py --port /dev/cu.usbmodem1103 --baud 115200
```

Then open **http://localhost:8000** (put it on the projector, full-screen the browser).

Flags: `--port`, `--baud` (115200), `--http` (8000), `--ws` (8001).

## Test without hardware

```bash
python3 bridge.py --mock        # replays a fake reception every 6s
```

Great for setting up the projector before the boards are ready.

## What the screen shows

- **Idle:** a radar sweep and "listening for the last link · id 5".
- **On reception:** the reconstructed sentence (amber = it drifted), an eyebrow with the
  original **seed** word (green) and how many links it survived, and the **station chain**
  `[0]→[1]→…→[5]` with each pair's contribution. Footer shows RSSI, layer count,
  reception count, and the serial port.

The seed is green (signal intact); every link is amber (mutation). The gap between the
seed word and the final sentence is the whole joke — made visible.

## Notes

- The page uses Google Fonts (Space Grotesk + JetBrains Mono) over the network. For a
  fully offline room, download those fonts and swap the `<link>` for local `@font-face`.
- `--mock` and headless testing: the reveal animations run on the browser clock, so a
  real reception drives them; mock mode is for wiring/projector setup, not pixel-timing.
