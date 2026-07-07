# Workshop — Broken Telephone over LoRa 📡

> **Your mission:** with **Claude Code** as your pair-programmer, write the firmware for one
> link in a physical radio chain. A message is born at device `#0`, hops pair-to-pair over
> **868 MHz LoRa**, and every link wraps it in its own layer. The final device peels all the
> layers off and prints the whole sentence. **The drift is the point.**

---

## 1. The big picture

```
 #0            #1        #2        #3        #4        #5           #6
[SEED]  ───►  [DUO] ──► [DUO] ──► [DUO] ──► [DUO] ──► [DUO]  ───► [SINK]
 always        L1        L2        L3        L4        L5         peels &
 transmits                                                        prints
```

- **`#0` — the Seed.** Not a duo. Transmits a starting frame **continuously**. (Facilitator's board.)
- **`#1`–`#5` — the five duos.** You are **one** of these. Your number **is your position in the chain** and your **unique id**.
- **`#6` — the Sink.** Not a duo. Listens to `#5`, **peels every layer**, and **prints the reconstructed sentence**. (Facilitator's board.)

Each link **listens** for the device *before* it, **wraps** what it caught inside its own layer
(header + its own payload contribution), and **transmits** the result to the device *after* it.

The frame grows like an **onion** 🧅 — one layer per link — and `#6` unwraps it.

---

## 2. Your job (as a duo)

You are device `#N` (your facilitator gives you `N`, from 1 to 5).

1. **Listen** on the LoRa channel. In your listening window, you'll hear noise and maybe
   several frames. **Accept a frame only if its `from_id == N-1`.** That's how you "detect
   the previous device." Reject everything else (wrong id, bad magic, bad CRC).
2. **Latch** the first valid frame you catch from `N-1` for this cycle.
3. **Wrap** it: build a **new** frame whose payload = *your own contribution* **+** *the entire
   frame you just caught, nested inside*. Set `from_id = N`.
4. **Transmit** your wrapped frame during your transmit window.
5. **Repeat** the listen→transmit cycle forever.

You build this firmware with **Claude Code**, targeting the on-air contract in §4.
**Everyone must obey the contract** or the chain won't connect — that's the whole game.

---

## 3. The protocol (layered)

Think of it as three layers — this is a real, if tiny, protocol stack:

| Layer | Name | Responsibility |
|------|------|----------------|
| **L3 — Application** | *Contribution* | Your link's own text snippet added to the sentence |
| **L2 — Framing** | *Header + nesting* | `from_id`, length, and the nested inner frame |
| **L1 — Physical** | *LoRa radio* | 868 MHz on-air params + MAGIC + CRC on the raw bytes |

**Nesting rule (the heart of it):**

```
frame(N)  =  HEADER(from_id = N)  +  CONTRIBUTION(N)  +  frame(N-1)
                                                          └─ the whole thing you caught
```

So by the time it reaches `#6`, the bytes on the air look like:

```
[ L5 hdr | "world" | [ L4 hdr | "lora" | [ L3 hdr | "over" | [ L2 hdr | "hops" |
   [ L1 hdr | "hello" | [ L0 seed frame ] ] ] ] ] ]
```

`#6` peels from the **outside in** (L5 → L1), collects each layer's contribution, reverses the
order, and prints the full sentence + the path of ids it travelled.

---

## 4. The on-air contract  ⚠️ EVERYONE MUST MATCH THIS

If any of these differ between boards, they won't hear each other. **Do not change them.**

### 4.1 Radio parameters (LoRa, 868 MHz)

| Parameter | Value |
|---|---|
| Frequency | **868.0 MHz** |
| Spreading factor (SF) | **9** |
| Bandwidth | **125 kHz** |
| Coding rate | **4/5** |
| Sync word | **0x34** |
| Preamble length | **8 symbols** |
| TX power | **14 dBm** |
| CRC (radio) | **ON** |

> 868 MHz is the EU high band, which matches the **NUCLEO-WL55JC1**'s RF matching network for
> good range. (Make sure 868 MHz is licence-free in your region.) Your facilitator will confirm
> the exact channel if the room needs to shift off 868.0.

### 4.2 Frame format (bytes, big-endian)

```
 offset  field        size   notes
 ──────  ───────────  ─────  ─────────────────────────────────────────────
   0     MAGIC        2      0xBT 0xEL   ("Broken TELephone") = 0x42 0x54
   2     from_id      1      sender's chain number (0..5)
   3     hop_count    1      how many layers are nested inside (0 for seed)
   4     payload_len  2      length of PAYLOAD in bytes (big-endian)
   6     PAYLOAD      var    CONTRIBUTION bytes, then the nested inner frame
  ...    CRC16        2      CRC-16/CCITT over bytes [0 .. end-of-payload]
```

- **MAGIC** (`0x42 0x54`) lets you lock onto a real frame and ignore garbage.
- **from_id** is the *only* address field. **You accept iff `from_id == your N − 1`.**
- **hop_count** = number of nested layers so far (seed = 0). Handy sanity check: the frame you
  accept should have `hop_count == N − 1`; the frame you send has `hop_count == N`.
- **payload_len** covers your CONTRIBUTION **plus** the full nested inner frame.
- **CRC16** is over everything from MAGIC through the end of PAYLOAD. Reject on mismatch.

### 4.3 Contribution format (inside PAYLOAD, before the nested frame)

```
 offset  field        size   notes
 ──────  ───────────  ─────  ─────────────────────────────────────────────
   0     contrib_len  1      length of your text snippet (0..64)
   1     contrib      var    UTF-8 text your link adds to the sentence
   ...   <nested inner frame follows immediately>
```

Your CONTRIBUTION is whatever word/phrase your link adds — **this is your creative part.**
(Translate it, uppercase it, add an emoji, append your team name... go wild. Just keep it valid
UTF-8 and ≤ 64 bytes so the onion doesn't overflow.)

### 4.4 Timing (listen X, transmit X, repeat)

- Fixed cycle: **listen for `X` seconds → transmit for `X` seconds → repeat.**
- Default **`X = 5` seconds** (facilitator may tune).
- During **listen**: RX mode, filter for `from_id == N-1`, latch the first valid frame.
- During **transmit**: send your latest wrapped frame repeatedly (several bursts is fine).
- `#0` transmits its seed frame continuously; `#6` only ever listens.

> Because everyone runs the same cycle length, the room self-synchronises within a few cycles —
> a caught frame propagates one link per cycle. Don't fight the timing; trust the loop.

---

## 5. Roles at the ends (facilitator boards — for reference)

**Device `#0` — Seed:** builds the base frame `from_id=0, hop_count=0`, CONTRIBUTION = the
starting sentence (e.g. `"the quick brown fox"`), no nested frame inside. Transmits forever.

**Device `#6` — Sink:** listens for `from_id == 5`. On a valid frame:
1. Peel layer by layer from the outside in (L5 → L1 → seed).
2. At each layer, read `contrib` and remember it with its `from_id`.
3. Reverse to seed-first order and **print** the reconstructed sentence + the id path,
   e.g. `[0]the quick brown fox [1]... [2]... → assembled: "..."`.

---

## 6. What to build with Claude Code

Your deliverable: **firmware for your NUCLEO-WL55JC1** (Arduino/STM32duino + a LoRa radio
library) that implements §2 against the contract in §4.

**Suggested Claude Code flow (use what you learned in Lecture 2):**

1. `cd` into your board's sketch folder and launch `claude`.
2. Run `/init` — or drop this `EXERCISE.md` in and tell Claude to read it. It's your spec.
3. Use **plan mode** (`Shift+Tab`): *"Read EXERCISE.md §4. Plan STM32duino firmware for a
   LoRa link at chain id N that listens, filters `from_id == N-1`, wraps with my layer, and
   transmits on a listen/transmit cycle. Ask me for my N and my contribution text."*
4. Review the plan. Approve. Let it write the sketch.
5. **Study the `reference-firmware/`** in this repo — adapt it, don't blind-copy. Make Claude
   explain the parts you don't understand.
6. Build, flash, and open the serial monitor. Iterate on diffs: *"it's not catching frames —
   here's the serial log, help me debug."*

**Definition of done:** on the serial monitor you can see your board (a) reject frames whose
`from_id != N-1`, (b) latch a valid frame from `N-1`, (c) transmit a well-formed wrapped frame
with `from_id = N` and `hop_count = N`.

---

## 7. Rules of the game

- ✅ **You may** make your CONTRIBUTION as creative as you like (that's the fun).
- ✅ **You may** re-implement the framing however you want internally...
- ⚠️ ...**as long as** the bytes on the air exactly match §4. The contract is sacred.
- ❌ **Don't** change radio params, MAGIC, the header layout, or the timing `X`.
- ❌ **Don't** touch a frame that isn't addressed from `N-1` — pass-through is not your job.

---

## 8. When it all comes together

The facilitator powers on `#0`. Cycle by cycle, the frame climbs the chain — you'll watch
`hop_count` tick up on each serial monitor. When `#6` finally catches a `from_id=5` frame, it
peels the onion and prints the sentence that travelled through all five of your links.

It will probably be gloriously mangled. **That's broken telephone.** 🎉

---

### Quick reference card

```
 my id .............. N   (1..5, from facilitator)
 accept frame iff ... MAGIC ok AND CRC ok AND from_id == N-1
 my frame ........... HEADER(from_id=N, hop_count=N) + [my contrib] + [caught frame]
 cycle .............. listen X s  ->  transmit X s  ->  repeat   (X=5 default)
 radio .............. 868.0 MHz, SF9, BW125, CR4/5, sync 0x34, +14 dBm
 MAGIC .............. 0x42 0x54
 CRC ................ CRC-16/CCITT over MAGIC..end-of-payload
```
