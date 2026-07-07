/*
 * bt_protocol.h — Broken Telephone over LoRa: shared on-air frame format.
 *
 * This header is the single source of truth for the wire format described in
 * workshop/EXERCISE.md §4. Every board (#0 seed, #1..#5 links, #6 sink) includes
 * it so the bytes on the air match exactly. Do NOT change the layout or the
 * radio parameters — if two boards disagree, they can't hear each other.
 *
 * Frame layout (big-endian multi-byte fields):
 *
 *   offset  field        size   notes
 *   ------  -----------  -----  ------------------------------------------------
 *     0     MAGIC        2      0x42 0x54  ("BT")
 *     2     from_id      1      sender's chain number (0..5)
 *     3     hop_count    1      number of nested layers inside (seed = 0)
 *     4     payload_len  2      length of PAYLOAD in bytes
 *     6     PAYLOAD      var    CONTRIBUTION, then the nested inner frame
 *    ...    CRC16        2      CRC-16/CCITT over bytes [0 .. end-of-payload]
 *
 * CONTRIBUTION (first bytes of PAYLOAD):
 *     0     contrib_len  1      length of this link's text snippet (0..64)
 *     1     contrib      var    UTF-8 text this link adds to the sentence
 *    ...    <nested inner frame follows immediately>
 */

#ifndef BT_PROTOCOL_H
#define BT_PROTOCOL_H

#include <stdint.h>
#include <string.h>

/* ---- On-air radio parameters (LoRa, 868 MHz EU). Keep identical on every board. ----
 * NOTE: the NUCLEO-WL55JC1 RF matching network is tuned for the high band, so we use
 * 868 MHz for reliable range. (The chip supports 433, but the board antenna does not
 * radiate well there.) 868 MHz is the EU ISM band — check it is legal in your region. */
#define BT_LORA_FREQ_MHZ     868.0f
#define BT_LORA_SF           9
#define BT_LORA_BW_KHZ       125.0f
#define BT_LORA_CR           5        /* coding rate 4/5 -> the "5" */
#define BT_LORA_SYNCWORD     0x34
#define BT_LORA_PREAMBLE     8
#define BT_LORA_TX_DBM       14
#define BT_LORA_TCXO_V       1.7f     /* NUCLEO-WL55JC1 TCXO control voltage */

/* ---- Frame constants ---- */
#define BT_MAGIC0            0x42     /* 'B' */
#define BT_MAGIC1            0x54     /* 'T' */
#define BT_HEADER_LEN        6        /* MAGIC(2)+from_id(1)+hop(1)+payload_len(2) */
#define BT_CRC_LEN           2
#define BT_MAX_CONTRIB       64       /* max bytes a single link may contribute */
#define BT_MAX_FRAME         240      /* keep within a single LoRa packet */

/* ---- Timing (seconds per listen / transmit window). Same on every board. ---- */
#define BT_WINDOW_SECS       5

/* -------------------------------------------------------------------------- */
/* CRC-16/CCITT (poly 0x1021, init 0xFFFF, no reflection, no final xor).      */
/* -------------------------------------------------------------------------- */
static inline uint16_t bt_crc16(const uint8_t *data, uint16_t len) {
  uint16_t crc = 0xFFFF;
  for (uint16_t i = 0; i < len; i++) {
    crc ^= (uint16_t)data[i] << 8;
    for (uint8_t b = 0; b < 8; b++) {
      crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
    }
  }
  return crc;
}

/* -------------------------------------------------------------------------- */
/* Build a frame.                                                             */
/*                                                                            */
/*   out          buffer to write into (>= BT_MAX_FRAME)                      */
/*   from_id      this sender's chain id                                      */
/*   hop_count    layers nested inside (0 for seed)                           */
/*   contrib      this link's text snippet (may be NULL if contrib_len 0)     */
/*   contrib_len  length of contrib (0..BT_MAX_CONTRIB)                       */
/*   inner        the caught frame to nest (may be NULL for the seed)         */
/*   inner_len    length of inner (0 for seed)                                */
/*                                                                            */
/* Returns total frame length written, or 0 on overflow / bad args.          */
/* -------------------------------------------------------------------------- */
static inline uint16_t bt_build_frame(uint8_t *out,
                                      uint8_t from_id, uint8_t hop_count,
                                      const uint8_t *contrib, uint8_t contrib_len,
                                      const uint8_t *inner, uint16_t inner_len) {
  if (contrib_len > BT_MAX_CONTRIB) return 0;

  /* PAYLOAD = [contrib_len][contrib...] + [inner frame...] */
  uint16_t payload_len = (uint16_t)(1 + contrib_len + inner_len);
  uint16_t total = (uint16_t)(BT_HEADER_LEN + payload_len + BT_CRC_LEN);
  if (total > BT_MAX_FRAME) return 0;

  uint16_t o = 0;
  out[o++] = BT_MAGIC0;
  out[o++] = BT_MAGIC1;
  out[o++] = from_id;
  out[o++] = hop_count;
  out[o++] = (uint8_t)(payload_len >> 8);
  out[o++] = (uint8_t)(payload_len & 0xFF);

  /* CONTRIBUTION */
  out[o++] = contrib_len;
  if (contrib_len && contrib) { memcpy(&out[o], contrib, contrib_len); o += contrib_len; }

  /* nested inner frame */
  if (inner_len && inner) { memcpy(&out[o], inner, inner_len); o += inner_len; }

  /* CRC over everything so far (header + payload) */
  uint16_t crc = bt_crc16(out, o);
  out[o++] = (uint8_t)(crc >> 8);
  out[o++] = (uint8_t)(crc & 0xFF);

  return o; /* == total */
}

/* -------------------------------------------------------------------------- */
/* Validate a received buffer as a well-formed frame.                         */
/* Checks MAGIC, length sanity, and CRC. Fills out the header fields.         */
/* Returns 1 if valid, 0 otherwise.                                           */
/* -------------------------------------------------------------------------- */
static inline int bt_parse_frame(const uint8_t *buf, uint16_t len,
                                 uint8_t *from_id, uint8_t *hop_count,
                                 uint16_t *payload_off, uint16_t *payload_len) {
  if (len < BT_HEADER_LEN + BT_CRC_LEN) return 0;
  if (buf[0] != BT_MAGIC0 || buf[1] != BT_MAGIC1) return 0;

  uint16_t plen = (uint16_t)((buf[4] << 8) | buf[5]);
  uint16_t expected = (uint16_t)(BT_HEADER_LEN + plen + BT_CRC_LEN);
  if (expected != len) return 0;                 /* length must match exactly */

  uint16_t crc_calc = bt_crc16(buf, (uint16_t)(len - BT_CRC_LEN));
  uint16_t crc_rx = (uint16_t)((buf[len - 2] << 8) | buf[len - 1]);
  if (crc_calc != crc_rx) return 0;              /* integrity check */

  if (from_id)     *from_id     = buf[2];
  if (hop_count)   *hop_count   = buf[3];
  if (payload_off) *payload_off = BT_HEADER_LEN;
  if (payload_len) *payload_len = plen;
  return 1;
}

/* -------------------------------------------------------------------------- */
/* Peel ONE layer.                                                            */
/*                                                                            */
/* Given a pointer to a frame's PAYLOAD and its length, split it into:        */
/*   - this layer's CONTRIBUTION (contrib_ptr / contrib_len), and             */
/*   - the nested inner frame that follows (inner_ptr / inner_len).           */
/*                                                                            */
/* If there is no nested frame (inner_len == 0) we've reached the seed layer. */
/* Returns 1 on success, 0 if the payload is malformed.                       */
/* -------------------------------------------------------------------------- */
static inline int bt_peel_payload(const uint8_t *payload, uint16_t payload_len,
                                  const uint8_t **contrib_ptr, uint8_t *contrib_len,
                                  const uint8_t **inner_ptr, uint16_t *inner_len) {
  if (payload_len < 1) return 0;
  uint8_t clen = payload[0];
  if ((uint16_t)(1 + clen) > payload_len) return 0;   /* contrib overruns payload */

  if (contrib_ptr) *contrib_ptr = &payload[1];
  if (contrib_len) *contrib_len = clen;

  uint16_t rest_off = (uint16_t)(1 + clen);
  uint16_t rest_len = (uint16_t)(payload_len - rest_off);
  if (inner_ptr) *inner_ptr = rest_len ? &payload[rest_off] : (const uint8_t *)0;
  if (inner_len) *inner_len = rest_len;
  return 1;
}

#endif /* BT_PROTOCOL_H */
