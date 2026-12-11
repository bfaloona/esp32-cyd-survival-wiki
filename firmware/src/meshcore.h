// Mesh messaging rules with no Arduino, radio or lock code, so they also build for the host tests
// (firmware/test/host). mesh.cpp owns the radio, the queues and the locks, and passes in millis().
#pragma once
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define MESH_NAME_LEN 12
#define MESH_TEXT_LEN 64
#define MESH_LOG      12
#define MESH_ACK_NAMES 6     // "got it" replies are counted past this, but only this many names are kept
#define MESH_PEERS    8

#define MESH_MAGIC 0x53      // 'S'
#define MESH_VER   1
#define MESH_VER_ACK 2       // "got it" replies; older firmware drops anything that isn't version 1
#define MESH_TTL   4         // hops a message may travel
#define MESH_RSV_HELLO 1     // rsv of a hello ping
#define MESH_RSV_ACK   2     // rsv of a "got it" reply

#define HELLO_MS 30000UL      // each board announces itself this often, so "heard" shows who is nearby
#define HEARD_MS 120000UL     // a board counts as nearby if we heard it within this long
#define POS_MS 15000UL        // hello interval while we share a position
#define POS_STALE_MS 90000UL  // a shared position older than this is not shown

// Rough distance from signal strength. These two numbers are tuned on real boards (see the range issue).
#define MESH_RSSI_1M  (-47)     // signal at 1 metre, dBm
#define MESH_PATH_N   2.5f      // path loss exponent: ~2 open ground, 3+ indoors or in woods

#pragma pack(push, 1)
struct MeshPkt {
  uint8_t magic, ver, ttl, rsv;
  uint32_t id;
  char from[MESH_NAME_LEN];
  char text[MESH_TEXT_LEN];
};
#pragma pack(pop)

struct MeshMsg {
  char from[MESH_NAME_LEN];
  char text[MESH_TEXT_LEN];
  bool mine;
  uint32_t ms;       // millis() when sent or received
  uint32_t seq;      // 1, 2, 3...: lets a phone ask for "everything after message N"
  uint32_t id;       // the id the message travels under, so "got it" replies can be matched to it
  uint8_t ackN;      // how many boards have said they got it (only counted for messages we sent)
  char ack[MESH_ACK_NAMES][MESH_NAME_LEN];   // the first few of those boards
};

struct MeshPeer {
  char name[MESH_NAME_LEN];
  int8_t rssi;           // dBm, smoothed; 0 = not measured yet (only heard through a relay)
  uint32_t ageS;         // seconds since we last heard it
  bool hasPos;           // the board shared a GPS position recently
  double lat, lon;
  uint32_t posAgeS;      // seconds since that position arrived
};

// Copies as much of src as fits and always ends dst with 0 (the same result as strlcpy, which a desktop
// C library may not have). cap must be at least 1.
inline void meshCopy(char *dst, const char *src, size_t cap) {
  size_t n = 0;
  while (n + 1 < cap && src[n]) { dst[n] = src[n]; n++; }
  dst[n] = 0;
}

inline void meshSanitize(char *s, size_t n) {
  s[n - 1] = 0;
  for (size_t i = 0; i < n && s[i]; i++) if ((uint8_t)s[i] < 32 || (uint8_t)s[i] > 126) s[i] = '?';
}

inline uint32_t meshKeyOf(const MeshPkt &p) {
  uint32_t h = p.id;
  for (int i = 0; i < MESH_NAME_LEN && p.from[i]; i++) h = h * 31 + (uint8_t)p.from[i];
  return h | 1;     // never 0, so 0 means "empty slot"
}

// Duplicate filter: the keys of the last SEEN_N packets
#define SEEN_N 64
struct MeshSeen {
  uint32_t seen[SEEN_N] = {};
  int pos = 0;
  bool before(uint32_t k) const {
    for (int i = 0; i < SEEN_N; i++) if (seen[i] == k) return true;
    return false;
  }
  void mark(uint32_t k) { seen[pos] = k; pos = (pos + 1) % SEEN_N; }
};

// ---- packets this board sends ----
inline void meshMakeText(MeshPkt &p, uint32_t id, const char *from, const char *text) {
  memset(&p, 0, sizeof(p));
  p.magic = MESH_MAGIC; p.ver = MESH_VER; p.ttl = MESH_TTL;
  p.id = id;
  meshCopy(p.from, from, sizeof(p.from));
  meshCopy(p.text, text, sizeof(p.text));
  meshSanitize(p.from, sizeof(p.from));
  meshSanitize(p.text, sizeof(p.text));
}

// "Got it" reply for message `id`: a tiny packet at the newer protocol version, which boards on older
// firmware ignore instead of showing as a blank message.
inline void meshMakeAck(MeshPkt &p, uint32_t id, const char *myName) {
  memset(&p, 0, sizeof(p));
  p.magic = MESH_MAGIC; p.ver = MESH_VER_ACK; p.rsv = MESH_RSV_ACK; p.ttl = MESH_TTL;
  p.id = id;
  meshCopy(p.from, myName, sizeof(p.from));
}

// Hello ping: direct neighbours only, not passed on. It carries our position when we share one.
inline void meshMakeHello(MeshPkt &h, uint32_t id, const char *myName, bool posValid, double lat, double lon) {
  memset(&h, 0, sizeof(h));
  h.magic = MESH_MAGIC; h.ver = MESH_VER; h.ttl = 1; h.rsv = MESH_RSV_HELLO;
  h.id = id;
  meshCopy(h.from, myName, sizeof(h.from));
  if (posValid) snprintf(h.text, sizeof(h.text), "P%.5f,%.5f", lat, lon);   // older boards ignore a hello's text
}

// The position in a hello's text. False when there is none (older boards send no text in hellos).
inline bool meshHelloPos(const char *text, double &la, double &lo) {
  return text[0] == 'P' && sscanf(text + 1, "%lf,%lf", &la, &lo) == 2 && fabs(la) <= 90 && fabs(lo) <= 180;
}

// The copy of a packet to pass on, with one hop fewer. False when the packet has no hops left.
// A hop count above the rule is cut to the rule: the sender chose it, and it may not be this firmware.
inline bool meshRelayCopy(const MeshPkt &p, MeshPkt &out) {
  if (p.ttl <= 1) return false;
  out = p;
  out.ttl = (uint8_t)((p.ttl > MESH_TTL ? MESH_TTL : p.ttl) - 1);
  return true;
}

// ---- packets this board receives ----
enum MeshRx : uint8_t {
  MESH_RX_DROP,     // not ours, a repeat, or our own packet coming back
  MESH_RX_ACK,      // "got it" reply: p.id is the message, p.from is who got it
  MESH_RX_HELLO,    // hello ping from another board
  MESH_RX_TEXT,     // a new message to show
};

// Cleans the packet's name and text, and says what to do with it. A new message or reply is marked as seen.
inline MeshRx meshClassify(MeshPkt &p, const char *myName, MeshSeen &seen) {
  if (p.magic != MESH_MAGIC || (p.ver != MESH_VER && p.ver != MESH_VER_ACK)) return MESH_RX_DROP;
  meshSanitize(p.from, sizeof(p.from));
  meshSanitize(p.text, sizeof(p.text));
  if (p.ver == MESH_VER_ACK) {
    if (p.rsv != MESH_RSV_ACK) return MESH_RX_DROP;
    uint32_t ak = meshKeyOf(p);
    if (seen.before(ak)) return MESH_RX_DROP;
    seen.mark(ak);
    if (strcmp(p.from, myName) == 0) return MESH_RX_DROP;
    return MESH_RX_ACK;
  }
  if (p.rsv == MESH_RSV_HELLO) return strcmp(p.from, myName) != 0 ? MESH_RX_HELLO : MESH_RX_DROP;   // hello pings are never relayed
  uint32_t k = meshKeyOf(p);
  if (seen.before(k)) return MESH_RX_DROP;
  seen.mark(k);
  if (strcmp(p.from, myName) == 0) return MESH_RX_DROP;   // someone using our name: don't show our own echo
  return MESH_RX_TEXT;
}

// ---- the message log (newest last) ----
struct MeshLog {
  MeshMsg v[MESH_LOG] = {};
  int n = 0;
  uint32_t seq = 0;     // sequence number of the newest message
  uint32_t changes = 0; // seq plus every "got it" reply

  void add(const char *from, const char *text, bool mine, uint32_t id, uint32_t nowMs) {
    if (n == MESH_LOG) { memmove(&v[0], &v[1], sizeof(MeshMsg) * (MESH_LOG - 1)); n--; }
    MeshMsg &m = v[n++];
    memset(&m, 0, sizeof(m));
    meshCopy(m.from, from, sizeof(m.from));
    meshCopy(m.text, text, sizeof(m.text));
    m.mine = mine;
    m.ms = nowMs;
    m.seq = ++seq;
    m.id = id;
    changes++;
  }

  // Another board says it got message `id`. Count it once per board, on the message we sent.
  void noteAck(uint32_t id, const char *who) {
    for (int i = 0; i < n; i++) {
      MeshMsg &m = v[i];
      if (!m.mine || m.id != id) continue;
      bool known = false;
      for (int k = 0; k < MESH_ACK_NAMES && k < m.ackN; k++) if (strcmp(m.ack[k], who) == 0) known = true;
      if (!known && m.ackN < 250) {
        if (m.ackN < MESH_ACK_NAMES) meshCopy(m.ack[m.ackN], who, MESH_NAME_LEN);
        m.ackN++;
        changes++;
      }
      break;
    }
  }

  // The newest `max` messages, oldest first.
  int snapshot(MeshMsg *out, int max, uint32_t *latestSeq) const {
    int c = n < max ? n : max;
    for (int i = 0; i < c; i++) out[i] = v[n - c + i];
    if (latestSeq) *latestSeq = seq;
    return c;
  }
};

// ---- boards heard recently ----
struct MeshPeerSlot { char name[MESH_NAME_LEN]; uint32_t ms; int8_t rssi; bool hasPos; double lat, lon; uint32_t posMs; };   // rssi 0 = never measured

struct MeshPeers {
  MeshPeerSlot p[MESH_PEERS] = {};

  // rssi is only passed for frames that came straight from the author (not a relay), 0 otherwise.
  void note(const char *name, int rssi, uint32_t nowMs, bool hasPos = false, double lat = 0, double lon = 0) {
    int free_i = -1, oldest = 0, hit = -1;
    for (int i = 0; i < MESH_PEERS; i++) {
      if (p[i].name[0] && strcmp(p[i].name, name) == 0) { hit = i; break; }
      if (!p[i].name[0] && free_i < 0) free_i = i;
      if (p[i].ms < p[oldest].ms) oldest = i;
    }
    if (hit >= 0) {
      p[hit].ms = nowMs;
      if (hasPos) { p[hit].hasPos = true; p[hit].lat = lat; p[hit].lon = lon; p[hit].posMs = nowMs; }
      if (rssi) p[hit].rssi = p[hit].rssi ? (int8_t)((p[hit].rssi * 3 + rssi) / 4) : (int8_t)rssi;   // smooth the jitter
    } else {
      int i = free_i >= 0 ? free_i : oldest;
      meshCopy(p[i].name, name, sizeof(p[i].name));
      p[i].ms = nowMs;
      p[i].rssi = (int8_t)rssi;
      p[i].hasPos = hasPos; p[i].lat = lat; p[i].lon = lon; p[i].posMs = hasPos ? nowMs : 0;
    }
  }

  int heard(uint32_t nowMs) const {
    int n = 0;
    for (const MeshPeerSlot &s : p) if (s.name[0] && nowMs - s.ms < HEARD_MS) n++;
    return n;
  }

  // Nearby boards, strongest signal first. Boards we have only heard via a relay have rssi 0 and go last.
  int list(MeshPeer *out, int max, uint32_t nowMs) const {
    int n = 0;
    for (const MeshPeerSlot &s : p) {
      if (!s.name[0] || nowMs - s.ms >= HEARD_MS || n >= max) continue;
      int i = n++;
      while (i > 0 && ((s.rssi ? s.rssi : -200) > (out[i - 1].rssi ? out[i - 1].rssi : -200))) { out[i] = out[i - 1]; i--; }
      meshCopy(out[i].name, s.name, sizeof(out[i].name));
      out[i].rssi = s.rssi;
      out[i].ageS = (nowMs - s.ms) / 1000;
      out[i].hasPos = s.hasPos && nowMs - s.posMs < POS_STALE_MS;
      out[i].lat = s.lat; out[i].lon = s.lon;
      out[i].posAgeS = (nowMs - s.posMs) / 1000;
    }
    return n;
  }
};

// Log-distance path loss: rssi = A - 10 * n * log10(d). A is the signal at 1 m, n depends on the surroundings.
// Metres, -1 if unknown. A rough guess only.
inline float meshDistanceM(int rssi) {
  if (!rssi) return -1;
  return powf(10.0f, ((float)MESH_RSSI_1M - rssi) / (10.0f * MESH_PATH_N));
}

inline int meshBars(int rssi) {   // 0..4
  if (!rssi) return 0;
  if (rssi >= -55) return 4;
  if (rssi >= -65) return 3;
  if (rssi >= -75) return 2;
  if (rssi >= -85) return 1;
  return 0;
}
