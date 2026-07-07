/*
 * seed_00.ino — Device #0, the SEED transmitter for Broken Telephone over LoRa.
 *
 * Role (see workshop/EXERCISE.md §5):
 *   - Builds the base frame:  from_id = 0, hop_count = 0,
 *     CONTRIBUTION = the starting sentence, NO nested inner frame.
 *   - Transmits it CONTINUOUSLY so link #1 can catch it any time.
 *
 * This is the facilitator's board. It never listens. Flash it, power it, walk away.
 *
 * Hardware: ST NUCLEO-WL55JC1 (STM32WL55, on-chip sub-GHz LoRa radio), 868 MHz.
 * Toolchain: Arduino / STM32duino  +  RadioLib (jgromes/RadioLib).
 *
 * Board select (Arduino IDE): STM32 MCU based boards -> Nucleo-64 ->
 *                             Board part number: "Nucleo WL55JC1".
 *
 * ---------------------------------------------------------------------------
 * CHANGE ME: set the seed sentence you want to launch down the chain.
 * ---------------------------------------------------------------------------
 */
static const char *SEED_SENTENCE = "Coconuts";

/* Gap between transmissions, in milliseconds. Larger = slower broadcast. */
static const uint32_t SEED_TX_INTERVAL_MS = 3000;

#include <RadioLib.h>
#include "bt_protocol.h"

/* ---------------------------------------------------------------------------
 * RadioLib on the STM32WL55's INTEGRATED radio.
 *
 * The STM32WLx class drives the on-chip SubGHz radio. On a NUCLEO-WL55JC1 the
 * antenna path is steered by an on-board RF switch (FE_CTRL1/2/3 lines). The
 * table below is the canonical mapping from RadioLib's STM32WL_Transmit
 * example for this Nucleo. Do not change it for this board.
 * ------------------------------------------------------------------------- */
STM32WLx radio = new STM32WLx_Module();

static const uint32_t rfswitch_pins[] = {
  PC3, PC4, PC5, RADIOLIB_NC, RADIOLIB_NC
};

static const Module::RfSwitchMode_t rfswitch_table[] = {
  // mode                  PC3  PC4  PC5
  { STM32WLx::MODE_IDLE,  { LOW,  LOW,  LOW  } },
  { STM32WLx::MODE_RX,    { HIGH, HIGH, LOW  } },
  { STM32WLx::MODE_TX_LP, { HIGH, HIGH, HIGH } },  // low-power PA path
  { STM32WLx::MODE_TX_HP, { HIGH, LOW,  HIGH } },  // high-power PA path
  END_OF_MODE_TABLE,
};

/* The seed frame is built once and reused. */
static uint8_t  frame[BT_MAX_FRAME];
static uint16_t frame_len = 0;

static void die(const char *what, int code) {
  Serial.print(F("FATAL: "));
  Serial.print(what);
  Serial.print(F(" failed, code "));
  Serial.println(code);
  while (true) { delay(1000); }
}

void setup() {
  Serial.begin(115200);
  while (!Serial && millis() < 3000) { }
  Serial.println(F("=== Broken Telephone — Device #0 (SEED) ==="));

  // Tell RadioLib how to steer the NUCLEO-WL55 RF switch, and use its TCXO.
  radio.setRfSwitchTable(rfswitch_pins, rfswitch_table);

  // Bring up the radio with our shared on-air parameters (EXERCISE.md §4.1).
  // begin(freq, bw, sf, cr, syncWord, power, preambleLength, tcxoVoltage)
  int st = radio.begin(
      BT_LORA_FREQ_MHZ,     // 868.0 MHz
      BT_LORA_BW_KHZ,       // 125 kHz
      BT_LORA_SF,           // SF9
      BT_LORA_CR,           // CR 4/5
      BT_LORA_SYNCWORD,     // 0x34
      BT_LORA_TX_DBM,       // +14 dBm
      BT_LORA_PREAMBLE,     // 8 symbols
      BT_LORA_TCXO_V        // 1.7 V TCXO (NUCLEO-WL55JC1)
  );
  if (st != RADIOLIB_ERR_NONE) die("radio.begin", st);

  // Radio-layer CRC on, so hardware also rejects corrupted packets.
  radio.setCRC(true);

  // Build the base seed frame ONCE: from_id=0, hop_count=0, no nested frame.
  uint8_t contrib_len = (uint8_t)strlen(SEED_SENTENCE);
  if (contrib_len > BT_MAX_CONTRIB) contrib_len = BT_MAX_CONTRIB;
  frame_len = bt_build_frame(frame,
                             /*from_id  */ 0,
                             /*hop_count*/ 0,
                             (const uint8_t *)SEED_SENTENCE, contrib_len,
                             /*inner    */ NULL, /*inner_len*/ 0);
  if (frame_len == 0) die("bt_build_frame", -1);

  Serial.print(F("Seed sentence : \""));
  Serial.print(SEED_SENTENCE);
  Serial.println(F("\""));
  Serial.print(F("Frame length  : "));
  Serial.print(frame_len);
  Serial.println(F(" bytes"));
  Serial.println(F("Transmitting continuously (from_id=0, hop_count=0)..."));
}

void loop() {
  int st = radio.transmit(frame, frame_len);
  if (st == RADIOLIB_ERR_NONE) {
    Serial.println(F("  tx ok"));
  } else {
    Serial.print(F("  tx err "));
    Serial.println(st);
  }
  // Gap between bursts so receivers get airtime to process.
  delay(SEED_TX_INTERVAL_MS);
}
