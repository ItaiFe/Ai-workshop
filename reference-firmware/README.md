# Reference firmware — Broken Telephone over LoRa

Study-and-adapt firmware for the NUCLEO-WL55JC1 boards. Duos should **read** this to
understand the on-air contract, then build their own link with Claude Code — don't blind-copy.

## Layout

```
reference-firmware/
  bt_protocol.h     # shared wire format (frame build/parse, CRC, radio params). Include everywhere.
  seed_00/          # Device #0 — the SEED. Facilitator board. Transmits the base frame forever.
  sink_06/          # Device #6 — the SINK. Facilitator board. (coming next)
  link_template/    # A skeleton link for duos #1..#5 to adapt. (coming next)
```

## Prerequisites (Arduino / STM32duino + RadioLib)

1. **Arduino IDE** (or arduino-cli).
2. **STM32 core**: Boards Manager → install *"STM32 MCU based boards"* (STMicroelectronics).
3. **RadioLib**: Library Manager → install *"RadioLib"* by Jan Gromeš.
4. Board select: **STM32 MCU based boards → Nucleo-64 → Board part number: "Nucleo WL55JC1"**.
5. Upload method: **STM32CubeProgrammer (SWD)** over the on-board ST-LINK (USB).

## Build & flash device #0 (the seed)

1. Open `seed_00/seed_00.ino`.
2. (Optional) change `SEED_SENTENCE` at the top — currently **"Coconuts"**.
3. Select the Nucleo WL55JC1 board + its ST-LINK serial port.
4. Upload. Open Serial Monitor @ **115200 baud**.
5. You should see the seed sentence, the frame length, then `tx ok` lines repeating.

The seed now transmits `from_id=0, hop_count=0` continuously on 868 MHz. Link #1 can latch it.

## The on-air contract

All boards must agree on the frame format and radio params. That single source of truth is
[`bt_protocol.h`](./bt_protocol.h) and [`../EXERCISE.md`](../EXERCISE.md) §4. Do not diverge.

## Notes verified against RadioLib

- The STM32WL55 has an **on-chip** SX126x-class radio; RadioLib's `STM32WLx` class drives it.
- The NUCLEO-WL55JC1 needs the RF-switch table on pins **{PC3, PC4, PC5}** and a **1.7 V TCXO**
  (both set in the sketch). These match RadioLib's official `STM32WLx` example for this board.
