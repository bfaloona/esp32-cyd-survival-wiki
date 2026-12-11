// Proof that a mesh packet comes from a board of our group, with no Arduino or radio code, so it also
// builds for the host tests (firmware/test/host). mesh.cpp seals each packet it sends and opens each
// packet it receives.
//
// Without a group key ("meshkey" in config.txt) a packet is 84 bytes and any radio in range can send one
// under any name. With a key, a packet travels with an 8 byte tag (HMAC-SHA256, cut short) and a board
// drops every packet whose tag does not fit. The key does not hide the text, and it does not stop a
// recorded packet from being sent again.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "meshcore.h"

// ---- SHA-256 and HMAC (FIPS 180-4, RFC 2104). Checked against published values in meshauth_tests.cpp ----
struct Sha256 {
  uint32_t h[8];
  uint8_t block[64];
  uint64_t total = 0;      // bytes taken so far

  Sha256() {
    static const uint32_t init[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    memcpy(h, init, sizeof(h));
  }

  static uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

  void compress() {
    static const uint32_t K[64] = {
      0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
      0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
      0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
      0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
      0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
      0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
      0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
      0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    uint32_t w[64];
    for (int i = 0; i < 16; i++)
      w[i] = ((uint32_t)block[i * 4] << 24) | ((uint32_t)block[i * 4 + 1] << 16) | ((uint32_t)block[i * 4 + 2] << 8) | block[i * 4 + 3];
    for (int i = 16; i < 64; i++) {
      uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
      uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
      w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
    for (int i = 0; i < 64; i++) {
      uint32_t t1 = hh + (rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
      uint32_t t2 = (rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
      hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
  }

  void add(const void *data, size_t len) {
    const uint8_t *p = (const uint8_t *)data;
    for (size_t i = 0; i < len; i++) {
      block[total++ % 64] = p[i];
      if (total % 64 == 0) compress();
    }
  }

  void finish(uint8_t out[32]) {
    uint64_t bits = total * 8;
    uint8_t pad = 0x80;
    add(&pad, 1);
    pad = 0;
    while (total % 64 != 56) add(&pad, 1);
    uint8_t lenBytes[8];
    for (int i = 0; i < 8; i++) lenBytes[i] = (uint8_t)(bits >> (56 - 8 * i));
    add(lenBytes, 8);
    for (int i = 0; i < 8; i++)
      for (int k = 0; k < 4; k++) out[i * 4 + k] = (uint8_t)(h[i] >> (24 - 8 * k));
  }
};

inline void hmacSha256(const uint8_t *key, size_t keyLen, const void *msg, size_t msgLen, uint8_t out[32]) {
  uint8_t k[64] = {};
  if (keyLen > 64) { Sha256 s; s.add(key, keyLen); s.finish(k); }
  else memcpy(k, key, keyLen);
  uint8_t pad[64], inner[32];
  for (int i = 0; i < 64; i++) pad[i] = k[i] ^ 0x36;
  Sha256 in;
  in.add(pad, 64); in.add(msg, msgLen); in.finish(inner);
  for (int i = 0; i < 64; i++) pad[i] = k[i] ^ 0x5c;
  Sha256 o;
  o.add(pad, 64); o.add(inner, 32); o.finish(out);
}

// PBKDF2 (RFC 8018) with HMAC-SHA256, one block of output: makes each guess at a key text cost `rounds` HMACs.
inline void pbkdf2Sha256(const char *text, size_t textLen, const char *salt, size_t saltLen, uint32_t rounds, uint8_t out[32]) {
  uint8_t u[32], first[64 + 4];
  if (saltLen > 64) saltLen = 64;
  memcpy(first, salt, saltLen);
  first[saltLen] = 0; first[saltLen + 1] = 0; first[saltLen + 2] = 0; first[saltLen + 3] = 1;   // block number 1
  hmacSha256((const uint8_t *)text, textLen, first, saltLen + 4, u);
  memcpy(out, u, 32);
  for (uint32_t r = 1; r < rounds; r++) {
    hmacSha256((const uint8_t *)text, textLen, u, 32, u);
    for (int i = 0; i < 32; i++) out[i] ^= u[i];
  }
}

// ---- the group key and the packet tag ----
#define MESH_KEY_ROUNDS 2000                               // about half a second on the board, once at start (not measured)
#define MESH_KEY_MIN   8                                   // shortest group key, in characters
#define MESH_TAG_LEN   8                                   // bytes of the HMAC that travel with a packet
#define MESH_FRAME_MAX (sizeof(MeshPkt) + MESH_TAG_LEN)    // longest frame on the radio

enum MeshKeyState : uint8_t {
  MESH_KEY_NONE,    // no key: packets as before, readable by boards on older firmware
  MESH_KEY_SET,     // packets are sealed, and only sealed packets are taken
  MESH_KEY_SHORT,   // a key under MESH_KEY_MIN characters: the mesh must not start (not "no key")
};

struct MeshAuth {
  MeshKeyState state = MESH_KEY_NONE;
  uint8_t key[32] = {};

  // The key text from config.txt. The radio key is made from it slowly: each packet shows its text and
  // tag, so a listener can try key texts on a computer, and a short or common text is found that way.
  void setKey(const char *text, size_t len) {
    memset(key, 0, sizeof(key));
    if (!len) { state = MESH_KEY_NONE; return; }
    if (len < MESH_KEY_MIN) { state = MESH_KEY_SHORT; return; }
    static const char label[] = "survival-wiki mesh key 1";
    pbkdf2Sha256(text, len, label, sizeof(label) - 1, MESH_KEY_ROUNDS, key);
    state = MESH_KEY_SET;
  }

  // The tag covers the whole packet except the hop count, which each relay changes.
  void tagOf(const MeshPkt &p, uint8_t tag[MESH_TAG_LEN]) const {
    MeshPkt c = p;
    c.ttl = 0;
    uint8_t mac[32];
    hmacSha256(key, sizeof(key), &c, sizeof(c), mac);
    memcpy(tag, mac, MESH_TAG_LEN);
  }

  // The length of a frame this board sends and takes. 0: none.
  size_t frameLen() const { return state == MESH_KEY_SET ? MESH_FRAME_MAX : state == MESH_KEY_NONE ? sizeof(MeshPkt) : 0; }

  // Writes the frame to send for p. Returns its length, 0 when nothing may be sent.
  size_t seal(const MeshPkt &p, uint8_t frame[MESH_FRAME_MAX]) const {
    if (state == MESH_KEY_SHORT) return 0;
    memcpy(frame, &p, sizeof(p));
    if (state == MESH_KEY_NONE) return sizeof(p);
    tagOf(p, frame + sizeof(p));
    return MESH_FRAME_MAX;
  }

  // The packet in a received frame. False when the frame is not one this board may take: with a key, a
  // frame with no tag or a wrong tag; with no key, a frame with a tag (this board cannot check it).
  bool open(const uint8_t *frame, size_t len, MeshPkt &p) const {
    if (!len || len != frameLen()) return false;
    memcpy(&p, frame, sizeof(p));
    if (state == MESH_KEY_NONE) return true;
    uint8_t tag[MESH_TAG_LEN];
    tagOf(p, tag);
    uint8_t diff = 0;                                      // no early exit: the time must not show how many bytes fit
    for (int i = 0; i < MESH_TAG_LEN; i++) diff |= (uint8_t)(tag[i] ^ frame[sizeof(p) + i]);
    return diff == 0;
  }
};
