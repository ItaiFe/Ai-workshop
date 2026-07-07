/*
 * sink_test.ino — TEMPORARY promiscuous receiver for bring-up / debugging.
 *
 * Unlike sink_06 (which only accepts from_id==5), this prints EVERYTHING it
 * hears on the LoRa channel: raw length, RSSI/SNR, whether it parses as a valid
 * Broken-Telephone frame, its from_id/hop_count, and a raw hex dump.
 *
 * Use it to confirm a board is actually receiving on-air (e.g. hearing the
 * seed #0 transmit "Coconuts"). NOT part of the real chain — throwaway tool.
 *
 * Hardware: NUCLEO-WL55JC1, 868 MHz. Toolchain: STM32duino + RadioLib.
 */

#include <RadioLib.h>
#include "bt_protocol.h"

STM32WLx radio = new STM32WLx_Module();

static const uint32_t rfswitch_pins[] = {
  PC3, PC4, PC5, RADIOLIB_NC, RADIOLIB_NC
};
static const Module::RfSwitchMode_t rfswitch_table[] = {
  { STM32WLx::MODE_IDLE,  { LOW,  LOW,  LOW  } },
  { STM32WLx::MODE_RX,    { HIGH, HIGH, LOW  } },
  { STM32WLx::MODE_TX_LP, { HIGH, HIGH, HIGH } },
  { STM32WLx::MODE_TX_HP, { HIGH, LOW,  HIGH } },
  END_OF_MODE_TABLE,
};

static volatile bool packet_ready = false;
static void on_rx(void) { packet_ready = true; }

static uint8_t rxbuf[BT_MAX_FRAME];
static uint32_t count = 0;

static void die(const char *what, int code) {
  Serial.print(F("FATAL: ")); Serial.print(what);
  Serial.print(F(" code ")); Serial.println(code);
  while (true) { delay(1000); }
}

void setup() {
  Serial.begin(115200);
  while (!Serial && millis() < 3000) { }
  Serial.println(F("=== Broken Telephone — PROMISCUOUS TEST RX ==="));

  radio.setRfSwitchTable(rfswitch_pins, rfswitch_table);
  int st = radio.begin(
      BT_LORA_FREQ_MHZ, BT_LORA_BW_KHZ, BT_LORA_SF, BT_LORA_CR,
      BT_LORA_SYNCWORD, BT_LORA_TX_DBM, BT_LORA_PREAMBLE, BT_LORA_TCXO_V);
  if (st != RADIOLIB_ERR_NONE) die("begin", st);
  radio.setCRC(true);

  radio.setDio1Action(on_rx);
  st = radio.startReceive();
  if (st != RADIOLIB_ERR_NONE) die("startReceive", st);

  Serial.println(F("Listening on 868.0 MHz, printing EVERYTHING heard..."));
}

void loop() {
  if (!packet_ready) return;
  packet_ready = false;

  int len = radio.getPacketLength();
  if (len <= 0 || len > (int)sizeof(rxbuf)) { radio.startReceive(); return; }

  int st = radio.readData(rxbuf, len);
  float rssi = radio.getRSSI();
  float snr  = radio.getSNR();
  radio.startReceive();               // re-arm immediately
  if (st != RADIOLIB_ERR_NONE) {
    Serial.print(F("[rx err ")); Serial.print(st); Serial.println(F("]"));
    return;
  }

  count++;
  Serial.print(F("#")); Serial.print(count);
  Serial.print(F("  len=")); Serial.print(len);
  Serial.print(F("  RSSI=")); Serial.print(rssi, 1);
  Serial.print(F("  SNR=")); Serial.print(snr, 1);

  uint8_t from_id, hop; uint16_t poff, plen;
  if (bt_parse_frame(rxbuf, (uint16_t)len, &from_id, &hop, &poff, &plen)) {
    Serial.print(F("  [VALID BT frame from_id="));
    Serial.print(from_id);
    Serial.print(F(" hop="));
    Serial.print(hop);
    Serial.print(F(" payload="));
    Serial.print(plen);
    Serial.print(F("]"));
    // show the outermost contribution as text if present
    const uint8_t *contrib; uint8_t clen;
    const uint8_t *inner;   uint16_t ilen;
    if (bt_peel_payload(rxbuf + poff, plen, &contrib, &clen, &inner, &ilen)) {
      Serial.print(F(" contrib=\""));
      for (uint8_t i = 0; i < clen; i++) Serial.write((char)contrib[i]);
      Serial.print(F("\""));
    }
  } else {
    Serial.print(F("  [not a BT frame]"));
  }

  // raw hex dump
  Serial.print(F("  raw:"));
  for (int i = 0; i < len; i++) {
    Serial.print(' ');
    if (rxbuf[i] < 0x10) Serial.print('0');
    Serial.print(rxbuf[i], HEX);
  }
  Serial.println();

  // Emit BT_JSON for the UI: peel every layer of whatever we heard (for the raw
  // seed this is just [{id:0,text:"Coconuts"}]; for a real chain it's all links).
  if (bt_parse_frame(rxbuf, (uint16_t)len, &from_id, &hop, &poff, &plen)) {
    emit_bt_json(rxbuf, (uint16_t)len);
  }
}

/* Peel all layers and emit one machine-readable BT_JSON line (seed-first). */
static void emit_bt_json(const uint8_t *frame, uint16_t len) {
  const uint8_t *contribs[8]; uint8_t clens[8]; uint8_t ids[8];
  int layers = 0;
  const uint8_t *cur = frame; uint16_t cur_len = len;

  while (layers < 8) {
    uint8_t fid, hp; uint16_t po, pl;
    if (!bt_parse_frame(cur, cur_len, &fid, &hp, &po, &pl)) break;
    const uint8_t *c; uint8_t cl; const uint8_t *in; uint16_t inl;
    if (!bt_peel_payload(cur + po, pl, &c, &cl, &in, &inl)) break;
    ids[layers] = fid; contribs[layers] = c; clens[layers] = cl; layers++;
    if (inl == 0) break;
    cur = in; cur_len = inl;
  }

  Serial.print(F("BT_JSON {\"layers\":["));
  for (int i = layers - 1; i >= 0; i--) {
    Serial.print(F("{\"id\":")); Serial.print(ids[i]);
    Serial.print(F(",\"text\":\""));
    for (uint8_t k = 0; k < clens[i]; k++) {
      uint8_t ch = contribs[i][k];
      if (ch == '"' || ch == '\\') { Serial.write('\\'); Serial.write((char)ch); }
      else if (ch < 0x20) Serial.write(' ');
      else Serial.write((char)ch);
    }
    Serial.print(F("\"}"));
    if (i > 0) Serial.print(',');
  }
  Serial.print(F("],\"sentence\":\""));
  for (int i = layers - 1; i >= 0; i--) {
    for (uint8_t k = 0; k < clens[i]; k++) {
      uint8_t ch = contribs[i][k];
      if (ch == '"' || ch == '\\') { Serial.write('\\'); Serial.write((char)ch); }
      else if (ch < 0x20) Serial.write(' ');
      else Serial.write((char)ch);
    }
    if (i > 0) Serial.print(' ');
  }
  Serial.println(F("\"}"));
}
