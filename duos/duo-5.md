# Duo #5 — Broken Telephone over LoRa 📡

> **You are link #5 of 5** in the chain. Your chain id — and your position — is **5**.
> You listen to **Duo #4**, wrap what you catch in **your own layer**, and transmit onward to
> the **Sink** (`#6`, which peels every layer and prints the sentence). You build your firmware with **Claude Code**.

---

## 1. Your place in the chain

```
 #0        #1        #2        #3        #4        #5          #6
[SEED] -> [ 1 ] -> [ 2 ] -> [ 3 ] -> [ 4 ] -> [ 5 ]  ->     [SINK]
                                     YOU         
```

- ⬅️  **You listen to:** **Duo #4** → its frames carry **`from_id = 4`**.
- ➡️  **You transmit to:** the **Sink** (`#6`, which peels every layer and prints the sentence).
- 🆔  **Your id / hop number:** **5**.

---

## 2. What you do, every cycle

Repeat forever:

1. **Listen** (RX) for **{X} seconds** (default `X = 5`).
2. **Filter the noise.** You'll hear lots of traffic. Accept a frame **only if**:
   - its `MAGIC` is correct **and**
   - its `CRC16` checks out **and**
   - **`from_id == 4`**  ← this is how you detect duo #4.
   Reject everything else (wrong id, bad magic, bad CRC). Sanity check: an accepted frame
   should have `hop_count == 4`.
3. **Latch** the first valid frame from `#4` this cycle.
4. **Wrap it** into a new frame that is *yours*:
   ```
   your_frame = HEADER(from_id = 5, hop_count = 5)
              + CONTRIBUTION(5)            <- your creative text snippet
              + the entire frame you caught  <- nested inside (the onion grows)
   ```
5. **Transmit** (TX) your wrapped frame for **{X} seconds** (send it a few times).
6. **Repeat.**

> Your layer nests the previous one inside it. The sink will
> peel all 5 layers off and reconstruct the whole sentence.

---

## 3. The on-air contract  ⚠️ MUST MATCH EVERY OTHER BOARD

If any board differs on these, the chain breaks. **Do not change them.**

### 3.1 Radio (LoRa, 868 MHz)

| Parameter | Value |
|---|---|
| Frequency | **868.0 MHz** |
| Spreading factor | **SF9** |
| Bandwidth | **125 kHz** |
| Coding rate | **4/5** |
| Sync word | **0x34** |
| Preamble | **8 symbols** |
| TX power | **14 dBm** |
| Radio CRC | **ON** |

### 3.2 Frame format (bytes, big-endian)

```
 offset  field        size   value for YOU (#5)
 ------  -----------  -----  --------------------------------------------
   0     MAGIC        2      0x42 0x54
   2     from_id      1      5        <- YOUR id when you transmit
   3     hop_count    1      5        <- layers nested inside your frame
   4     payload_len  2      len(CONTRIBUTION + nested caught frame)
   6     PAYLOAD      var    your contribution, then the frame you caught
  ...    CRC16        2      CRC-16/CCITT over bytes [0 .. end-of-payload]
```

When **listening**, you are looking for a frame with **`from_id == 4`**.

### 3.3 Your contribution (first bytes of PAYLOAD)

```
 offset  field        size   notes
 ------  -----------  -----  --------------------------------------------
   0     contrib_len  1      length of your snippet (0..64)
   1     contrib      var    UTF-8 text YOUR link adds to the sentence
   ...   <the nested frame you caught follows immediately>
```

**Your contribution is your creative part.** Add a word, translate it, uppercase it, add an
emoji, stamp your team name — anything valid UTF-8, ≤ 64 bytes.

### 3.4 Timing

- Cycle = **listen `X`s → transmit `X`s → repeat**, default **`X = 5`**.
- `#0` transmits continuously; `#6` only listens. You do both, in turn.

---

## 4. Build it with Claude Code

1. `cd` into your board's sketch folder and launch `claude`.
2. Tell Claude to **read this file** — it's your spec. Point it at `../reference-firmware/`.
3. **Plan mode** (`Shift+Tab`), then prompt something like:

   > "Read this Duo #5 exercise. Plan STM32duino firmware for a NUCLEO-WL55JC1 LoRa link.
   > It must listen on the channel in §3.1, accept a frame **only if `from_id == 4`**
   > (checking MAGIC + CRC first), latch it, then transmit a wrapped frame with
   > `from_id = 5`, `hop_count = 5`, my contribution prepended, and the caught frame
   > nested inside — on a listen `X`s / transmit `X`s cycle. Ask me for my contribution text."

4. Review the plan, approve, let it write the sketch. **Study & adapt** the reference firmware —
   make Claude explain anything you don't follow.
5. Build → flash → open the serial monitor. Debug from the logs by pasting them back to Claude.

### ✅ Definition of done

On your serial monitor you can see your board:
- reject frames whose `from_id != 4`,
- latch a valid frame from `#4`,
- transmit a well-formed frame with `from_id = 5` and `hop_count = 5`.

---

## 5. Rules

- ✅ Be as creative as you want with your **contribution** (this is what makes the final sentence fun).
- ⚠️ The **bytes on the air** must match §3 exactly — the contract is sacred.
- ❌ Don't change radio params, MAGIC, header layout, or the timing `X`.
- ❌ Only ever wrap a frame from **`from_id == 4`**. Ignore everything else.

---

### Quick card — Duo #5

```
 my id .............. 5
 listen for ......... from_id == 4   (+ MAGIC ok + CRC ok)
 my frame ........... from_id=5, hop_count=5, [my contrib] + [caught frame]
 cycle .............. listen X s -> transmit X s -> repeat   (X=5)
 radio .............. 868.0 MHz, SF9, BW125, CR4/5, sync 0x34, +14 dBm
 MAGIC .............. 0x42 0x54     CRC .. CRC-16/CCITT over MAGIC..payload
```

*Full protocol reference: see `../EXERCISE.md`.*
