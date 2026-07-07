/*
 * sink_06.ino — Device #6, the SINK (final receiver) for Broken Telephone over LoRa.
 *
 * Role (see workshop/EXERCISE.md §5):
 *   - Listens continuously on the LoRa channel.
 *   - Accepts a frame ONLY if from_id == 5 (the last link, duo #5).
 *   - Peels every nested layer (L5 -> L1 -> seed), collecting each layer's
 *     CONTRIBUTION and the id that added it.
 *   - Prints the full reconstructed sentence (seed-first order) and the id path.
 *
 * This is the facilitator's board. It never transmits. Flash it, power it,
 * watch the serial monitor for the beautifully mangled result.
 *
 * Hardware: ST NUCLEO-WL55JC1 (STM32WL55, on-chip sub-GHz LoRa radio), 868 MHz.
 * Toolchain: Arduino / STM32duino  +  RadioLib (jgromes/RadioLib).
 *
 * Board select (Arduino IDE): STM32 MCU based boards -> Nucleo-64 ->
 *                             Board part number: "Nucleo WL55JC1".
 */

#include <RadioLib.h>
#include "bt_protocol.h"

/* Which link do we expect to hear from? The last one. */
#define SINK_ACCEPT_FROM   5

/* Max layers we'll peel (seed + 5 links = 6). Guards against malformed onions. */
#define MAX_LAYERS         8

/* ---------------------------------------------------------------------------
 * RadioLib on the STM32WL55's integrated radio (NUCLEO-WL55JC1).
 * RF-switch table and pins are the canonical values for this Nucleo.
 * ------------------------------------------------------------------------- */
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

/* Set by the radio ISR when a packet has been received. */
static volatile bool packet_ready = false;
static void on_rx(void) { packet_ready = true; }

static uint8_t rxbuf[BT_MAX_FRAME];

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
  Serial.println(F("=== Broken Telephone — Device #6 (SINK) ==="));

  radio.setRfSwitchTable(rfswitch_pins, rfswitch_table);

  int st = radio.begin(
      BT_LORA_FREQ_MHZ,     // 868.0 MHz
      BT_LORA_BW_KHZ,       // 125 kHz
      BT_LORA_SF,           // SF9
      BT_LORA_CR,           // CR 4/5
      BT_LORA_SYNCWORD,     // 0x34
      BT_LORA_TX_DBM,       // +14 dBm (unused here, but keep params identical)
      BT_LORA_PREAMBLE,     // 8 symbols
      BT_LORA_TCXO_V        // 1.7 V TCXO
  );
  if (st != RADIOLIB_ERR_NONE) die("radio.begin", st);
  radio.setCRC(true);

  // Interrupt-driven receive: on_rx() fires when a packet lands.
  radio.setDio1Action(on_rx);
  st = radio.startReceive();
  if (st != RADIOLIB_ERR_NONE) die("radio.startReceive", st);

  Serial.print(F("Listening for from_id == "));
  Serial.print(SINK_ACCEPT_FROM);
  Serial.println(F(" ... (only the last link is accepted)"));
}

/* Print a contribution safely (it's UTF-8 bytes, not necessarily terminated). */
static void print_bytes(const uint8_t *p, uint8_t n) {
  for (uint8_t i = 0; i < n; i++) Serial.write((char)p[i]);
}

/* Print bytes with JSON string escaping so the BT_JSON line stays valid even
 * if a link's contribution contains quotes, backslashes, or control chars. */
static void print_json_escaped(const uint8_t *p, uint8_t n) {
  for (uint8_t i = 0; i < n; i++) {
    uint8_t c = p[i];
    if (c == '"' || c == '\\') { Serial.write('\\'); Serial.write((char)c); }
    else if (c == '\n')        { Serial.print(F("\\n")); }
    else if (c == '\r')        { Serial.print(F("\\r")); }
    else if (c == '\t')        { Serial.print(F("\\t")); }
    else if (c < 0x20)         { Serial.print(F("\\u00")); /* rare ctrl */
                                 const char *h = "0123456789abcdef";
                                 Serial.write(h[(c >> 4) & 0xF]);
                                 Serial.write(h[c & 0xF]); }
    else                       { Serial.write((char)c); }
  }
}

/*
 * Peel the whole onion and print it.
 * We collect each layer's (from_id, contrib) as we descend, then print in
 * seed-first order to reconstruct the sentence in the order it was built.
 */
static void peel_and_print(const uint8_t *frame, uint16_t len) {
  // Collected layers, outermost first (index 0 = link #5).
  const uint8_t *contribs[MAX_LAYERS];
  uint8_t        clens[MAX_LAYERS];
  uint8_t        ids[MAX_LAYERS];
  int layers = 0;

  const uint8_t *cur = frame;
  uint16_t cur_len = len;

  while (layers < MAX_LAYERS) {
    uint8_t from_id, hop;
    uint16_t poff, plen;
    if (!bt_parse_frame(cur, cur_len, &from_id, &hop, &poff, &plen)) {
      Serial.println(F("  (malformed inner frame — stopping peel)"));
      break;
    }

    const uint8_t *contrib; uint8_t clen;
    const uint8_t *inner;   uint16_t inner_len;
    if (!bt_peel_payload(cur + poff, plen, &contrib, &clen, &inner, &inner_len)) {
      Serial.println(F("  (malformed payload — stopping peel)"));
      break;
    }

    ids[layers]      = from_id;
    contribs[layers] = contrib;
    clens[layers]    = clen;
    layers++;

    if (inner_len == 0) break;   // reached the seed layer; no more nesting
    cur = inner;
    cur_len = inner_len;
  }

  // Show the peel order (as received: link 5 -> ... -> seed).
  Serial.print(F("  peeled "));
  Serial.print(layers);
  Serial.println(F(" layers (outer -> inner):"));
  for (int i = 0; i < layers; i++) {
    Serial.print(F("    ["));
    Serial.print(ids[i]);
    Serial.print(F("] \""));
    print_bytes(contribs[i], clens[i]);
    Serial.println(F("\""));
  }

  // Reconstruct seed-first: reverse the collected order.
  Serial.print(F("  >>> SENTENCE: "));
  for (int i = layers - 1; i >= 0; i--) {
    print_bytes(contribs[i], clens[i]);
    if (i > 0) Serial.write(' ');
  }
  Serial.println();

  // Machine-readable line for the UI bridge (one compact JSON per reception).
  // Format: BT_JSON {"layers":[{"id":0,"text":"..."},...],"sentence":"..."}
  // The layers array is seed-first (order the sentence was built).
  Serial.print(F("BT_JSON {\"layers\":["));
  for (int i = layers - 1; i >= 0; i--) {
    Serial.print(F("{\"id\":"));
    Serial.print(ids[i]);
    Serial.print(F(",\"text\":\""));
    print_json_escaped(contribs[i], clens[i]);
    Serial.print(F("\"}"));
    if (i > 0) Serial.print(',');
  }
  Serial.print(F("],\"sentence\":\""));
  for (int i = layers - 1; i >= 0; i--) {
    print_json_escaped(contribs[i], clens[i]);
    if (i > 0) Serial.print(' ');
  }
  Serial.println(F("\"}"));
  Serial.println();
}

void loop() {
  if (!packet_ready) return;
  packet_ready = false;

  int len = radio.getPacketLength();
  if (len <= 0 || len > (int)sizeof(rxbuf)) {
    radio.startReceive();
    return;
  }

  int st = radio.readData(rxbuf, len);
  float rssi = radio.getRSSI();

  // Re-arm the receiver right away so we don't miss the next packet.
  radio.startReceive();

  if (st != RADIOLIB_ERR_NONE) return;

  uint8_t from_id, hop;
  uint16_t poff, plen;
  if (!bt_parse_frame(rxbuf, (uint16_t)len, &from_id, &hop, &poff, &plen)) {
    return;                         // not a valid Broken-Telephone frame
  }
  if (from_id != SINK_ACCEPT_FROM) {
    return;                         // heard some other link — ignore
  }

  Serial.print(F("--- caught frame from #"));
  Serial.print(from_id);
  Serial.print(F("  (hop_count="));
  Serial.print(hop);
  Serial.print(F(", "));
  Serial.print(len);
  Serial.print(F(" bytes, RSSI "));
  Serial.print(rssi, 1);
  Serial.println(F(" dBm) ---"));

  peel_and_print(rxbuf, (uint16_t)len);
}
