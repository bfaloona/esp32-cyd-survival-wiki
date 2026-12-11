#include "mesh.h"
#include "meshauth.h"
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>

static const uint8_t BCAST[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

static bool active = false;
static char myName[MESH_NAME_LEN] = "";
static int unread = 0;
static bool gotNew = false;
static uint32_t lastSendMs = 0;
static uint32_t nextHello = 0;
static MeshAuth auth;        // the group key. Set before meshBegin, read by the main task only

// Signal strength of recent ESP-NOW frames, by sender MAC. The normal receive callback does not
// report RSSI, so a passive packet sniffer (management frames only) reads it from the radio header.
struct RssiEntry { uint8_t mac[6]; int8_t rssi; uint32_t ms; };
static RssiEntry rssiTab[8];

static void onSniff(void *buf, wifi_promiscuous_pkt_type_t type) {
  if (type != WIFI_PKT_MGMT) return;
  const wifi_promiscuous_pkt_t *pkt = (const wifi_promiscuous_pkt_t *)buf;
  const uint8_t *p = pkt->payload;
  if (pkt->rx_ctrl.sig_len < 28) return;
  if (p[0] != 0xD0) return;                                              // action frame
  if (p[24] != 0x7F || p[25] != 0x18 || p[26] != 0xFE || p[27] != 0x34) return;   // vendor action, Espressif OUI = ESP-NOW
  const uint8_t *src = p + 10;
  int slot = 0;
  for (int i = 0; i < 8; i++) {
    if (memcmp(rssiTab[i].mac, src, 6) == 0) { slot = i; break; }
    if (rssiTab[i].ms < rssiTab[slot].ms) slot = i;
  }
  memcpy(rssiTab[slot].mac, src, 6);
  rssiTab[slot].rssi = pkt->rx_ctrl.rssi;
  rssiTab[slot].ms = millis();
}

static int8_t rssiFor(const uint8_t *mac) {
  for (int i = 0; i < 8; i++)
    if (memcmp(rssiTab[i].mac, mac, 6) == 0 && millis() - rssiTab[i].ms < 500) return rssiTab[i].rssi;
  return 0;                                                              // unknown
}

// Receive queue (filled from the Wi-Fi task, drained in meshLoop)
#define RXQ 8
struct Rx { uint8_t frame[MESH_FRAME_MAX]; uint8_t len; int8_t rssi; };   // the tag is checked in meshLoop, not in the Wi-Fi task
static Rx rxq[RXQ];
static volatile int rxHead = 0, rxTail = 0;
static portMUX_TYPE rxMux = portMUX_INITIALIZER_UNLOCKED;

static MeshSeen seen;        // duplicate filter

// Re-broadcasts waiting for their random delay
struct Pending { MeshPkt p; uint32_t due; bool used; };
static Pending pend[12];

static bool myPosValid = false;
static double myLat = 0, myLon = 0;

// The message log and peer table are read by the web server task (phone chat page), so they are
// guarded by a spinlock. Keep the locked sections short.
static portMUX_TYPE dataMux = portMUX_INITIALIZER_UNLOCKED;
static MeshLog mlog;
static MeshPeers peers;

static void addLog(const char *from, const char *text, bool mine, uint32_t id = 0) {
  portENTER_CRITICAL(&dataMux);
  mlog.add(from, text, mine, id, millis());
  portEXIT_CRITICAL(&dataMux);
}

static void noteAck(uint32_t id, const char *who) {
  portENTER_CRITICAL(&dataMux);
  mlog.noteAck(id, who);
  portEXIT_CRITICAL(&dataMux);
}

int meshSnapshot(MeshMsg *out, int max, uint32_t *latestSeq) {
  portENTER_CRITICAL(&dataMux);
  int n = mlog.snapshot(out, max, latestSeq);
  portEXIT_CRITICAL(&dataMux);
  return n;
}

static void notePeer(const char *name, int rssi, bool hasPos = false, double lat = 0, double lon = 0) {
  portENTER_CRITICAL(&dataMux);
  peers.note(name, rssi, millis(), hasPos, lat, lon);
  portEXIT_CRITICAL(&dataMux);
}

static void onRecv(const uint8_t *mac, const uint8_t *data, int len) {
  if (len <= 0 || (size_t)len != auth.frameLen()) return;   // a frame the key check would drop takes no queue slot
  int8_t rssi = rssiFor(mac);
  portENTER_CRITICAL(&rxMux);
  int next = (rxHead + 1) % RXQ;
  if (next != rxTail) { memcpy(rxq[rxHead].frame, data, len); rxq[rxHead].len = (uint8_t)len; rxq[rxHead].rssi = rssi; rxHead = next; }
  portEXIT_CRITICAL(&rxMux);
}

static void onSent(const uint8_t *mac, esp_now_send_status_t st) {}

static void defaultName() {
  if (myName[0]) return;
  uint64_t mac = ESP.getEfuseMac();
  snprintf(myName, sizeof(myName), "N%02X%02X", (uint8_t)(mac >> 32), (uint8_t)(mac >> 40));
}

bool meshActive() { return active; }
void meshSetKey(const char *text) { auth.setKey(text, strlen(text)); }
bool meshKeyTooShort() { return auth.state == MESH_KEY_SHORT; }
bool meshKeySet() { return auth.state == MESH_KEY_SET; }
const char *meshName() { defaultName(); return myName; }
void meshSetName(const char *name) {
  String t = String(name);
  t.trim();
  if (!t.length()) { myName[0] = 0; defaultName(); return; }
  strlcpy(myName, t.c_str(), sizeof(myName));
  meshSanitize(myName, sizeof(myName));
}

bool meshBegin(uint8_t channel, bool apActive) {
  meshEnd();
  defaultName();
  if (auth.state == MESH_KEY_SHORT) {      // the user asked for a group key: do not run without one
    Serial.println("[mesh] not started: the meshkey in config.txt has under 8 characters");
    return false;
  }
  if (!apActive) {                       // hotspot off: bring the radio up ourselves, on the same channel
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.disconnect();
    esp_wifi_set_promiscuous(true);
    esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);
    esp_wifi_set_promiscuous(false);
  }
  if (esp_now_init() != ESP_OK) { Serial.println("[mesh] esp_now_init failed"); return false; }
  esp_now_register_recv_cb(onRecv);
  esp_now_register_send_cb(onSent);
  esp_now_peer_info_t peer;
  memset(&peer, 0, sizeof(peer));
  memcpy(peer.peer_addr, BCAST, 6);
  peer.channel = 0;                      // current channel
  peer.encrypt = false;
  peer.ifidx = apActive ? WIFI_IF_AP : WIFI_IF_STA;
  if (esp_now_add_peer(&peer) != ESP_OK) { Serial.println("[mesh] add_peer failed"); esp_now_deinit(); return false; }
  // The signal listener (promiscuous mode) stops phones from joining the hotspot, so it only runs when the
  // hotspot is off. With the hotspot on, boards still talk, but there is no signal-based distance.
  if (!apActive) {
    wifi_promiscuous_filter_t filt;
    filt.filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT;     // management frames only: ESP-NOW rides in these
    esp_wifi_set_promiscuous_filter(&filt);
    esp_wifi_set_promiscuous_rx_cb(onSniff);
    esp_wifi_set_promiscuous(true);
  }
  active = true;
  nextHello = millis() + 1500 + (esp_random() % 2000);
  Serial.printf("[mesh] on, name %s, channel %d, %s, %s\n", myName, channel, apActive ? "with hotspot" : "radio only",
                auth.state == MESH_KEY_SET ? "group key set" : "no group key");
  return true;
}

void meshEnd() {
  if (!active) return;
  esp_wifi_set_promiscuous(false);
  esp_now_deinit();
  active = false;
  for (auto &p : pend) p.used = false;
}

static void txPkt(const MeshPkt &p) {
  uint8_t frame[MESH_FRAME_MAX];
  size_t len = auth.seal(p, frame);
  if (len) esp_now_send(BCAST, frame, len);
}

static bool sendAs(const char *from, const char *text) {
  if (!active) return false;
  uint32_t now = millis();
  if (now - lastSendMs < 700) return false;      // simple rate limit
  lastSendMs = now;
  MeshPkt p;
  meshMakeText(p, esp_random(), from, text);
  seen.mark(meshKeyOf(p));
  addLog(p.from, p.text, true, p.id);
  txPkt(p);
  Serial.printf("[mesh] sent message %08x from %s\n", (unsigned)p.id, p.from);
  return true;
}

bool meshSend(const char *text) { return sendAs(myName, text); }

// Messages typed on a phone wait here until meshLoop (the main task) can send them.
struct OutReq { char from[MESH_NAME_LEN]; char text[MESH_TEXT_LEN]; };
#define OUTQ 4
static OutReq outq[OUTQ];
static volatile int outHead = 0, outTail = 0;
static portMUX_TYPE outMux = portMUX_INITIALIZER_UNLOCKED;

bool meshQueueSend(const char *from, const char *text) {
  if (!active || !text || !text[0]) return false;
  bool ok = false;
  portENTER_CRITICAL(&outMux);
  int next = (outHead + 1) % OUTQ;
  if (next != outTail) {
    strlcpy(outq[outHead].from, (from && from[0]) ? from : "Phone", sizeof(outq[0].from));
    strlcpy(outq[outHead].text, text, sizeof(outq[0].text));
    outHead = next;
    ok = true;
  }
  portEXIT_CRITICAL(&outMux);
  return ok;
}

// Pass a packet on with one hop fewer, after a short random delay so boards don't all talk at once.
static void relay(const MeshPkt &p, uint32_t now) {
  MeshPkt out;
  if (!meshRelayCopy(p, out)) return;            // no hops left
  for (auto &q : pend) {
    if (q.used) continue;
    q.p = out;
    q.due = now + 30 + (esp_random() % 120);
    q.used = true;
    return;
  }
}

// "Got it" reply for message `id`, sent after a short random delay.
static void queueAck(uint32_t id, uint32_t now) {
  for (auto &q : pend) {
    if (q.used) continue;
    meshMakeAck(q.p, id, myName);
    seen.mark(meshKeyOf(q.p));                         // so we ignore our own reply when it comes back around
    Serial.printf("[mesh] will tell the sender we got message %08x\n", (unsigned)id);
    q.due = now + 60 + (esp_random() % 200);
    q.used = true;
    return;
  }
}

void meshLoop() {
  if (!active) return;
  uint32_t now = millis();
  // send one waiting phone message (the rate limit decides when the next one may go)
  if (outTail != outHead && now - lastSendMs >= 700) {
    OutReq r;
    portENTER_CRITICAL(&outMux);
    memcpy(&r, &outq[outTail], sizeof(OutReq));
    outTail = (outTail + 1) % OUTQ;
    portEXIT_CRITICAL(&outMux);
    sendAs(r.from, r.text);
  }
  // drain received packets
  while (true) {
    MeshPkt p;
    Rx rx;
    portENTER_CRITICAL(&rxMux);
    bool have = rxTail != rxHead;
    if (have) { rx = rxq[rxTail]; rxTail = (rxTail + 1) % RXQ; }
    portEXIT_CRITICAL(&rxMux);
    if (!have) break;
    int8_t rssi = rx.rssi;
    if (!auth.open(rx.frame, rx.len, p)) continue;     // before the repeat filter, the log and the relay
    switch (meshClassify(p, myName, seen)) {
      case MESH_RX_ACK:
        Serial.printf("[mesh] %s says it got message %08x\n", p.from, (unsigned)p.id);
        noteAck(p.id, p.from);
        relay(p, now);                             // acks hop too, so far-away boards can confirm
        break;
      case MESH_RX_HELLO: {                        // note the board, nothing else. rssi is the author's
        double la = 0, lo = 0;
        bool pos = meshHelloPos(p.text, la, lo);
        notePeer(p.from, rssi, pos, la, lo);
        break;
      }
      case MESH_RX_TEXT:
        addLog(p.from, p.text, false, p.id);
        Serial.printf("[mesh] from %s: %s (ttl %d, rssi %d)\n", p.from, p.text, p.ttl, rssi);
        unread++;
        gotNew = true;
        queueAck(p.id, now);                       // tell the sender we got it
        relay(p, now);                             // and pass it on after a short random delay
        break;
      case MESH_RX_DROP:
        break;
    }
  }
  for (auto &q : pend) {
    if (q.used && (int32_t)(now - q.due) >= 0) { txPkt(q.p); q.used = false; }
  }
  if ((int32_t)(now - nextHello) >= 0) {           // hello ping: direct neighbours only, not passed on
    nextHello = now + (myPosValid ? POS_MS : HELLO_MS);
    MeshPkt h;
    meshMakeHello(h, esp_random(), myName, myPosValid, myLat, myLon);
    txPkt(h);
  }
}

#ifdef SHOT_SERIAL
// Screenshot builds only: fill the inbox with a believable conversation.
void meshDemo() {
  mlog.n = 0;
  addLog("Jim", "Made it to the ridge. Water at the creek.", false);
  mlog.v[mlog.n - 1].ms = millis() - 14 * 60000UL;
  addLog("Sam", "Copy. Heading your way.", false);
  mlog.v[mlog.n - 1].ms = millis() - 9 * 60000UL;
  addLog("me", "Need help", true);
  strlcpy(mlog.v[mlog.n - 1].from, myName, sizeof(mlog.v[0].from));
  mlog.v[mlog.n - 1].ackN = 2;
  strlcpy(mlog.v[mlog.n - 1].ack[0], "Jim", MESH_NAME_LEN);
  strlcpy(mlog.v[mlog.n - 1].ack[1], "Sam", MESH_NAME_LEN);
  mlog.v[mlog.n - 1].ms = millis() - 3 * 60000UL;
  addLog("Sam", "On my way, 10 minutes out.", false);
  mlog.v[mlog.n - 1].ms = millis() - 20000UL;
  for (auto &p : peers.p) p.name[0] = 0;
  notePeer("Jim", -52);
  notePeer("Sam", -71);
  notePeer("Alex", -84);
}
#endif

void meshSetMyPos(bool valid, double lat, double lon) { myPosValid = valid; myLat = lat; myLon = lon; }

uint32_t meshLastSeq() { return mlog.seq; }
uint32_t meshChangeCount() { return mlog.changes; }
int meshCount() { return mlog.n; }
const MeshMsg &meshAt(int i) { return mlog.v[i]; }
bool meshTakeNew() { bool g = gotNew; gotNew = false; return g; }
int meshUnread() { return unread; }
void meshMarkRead() { unread = 0; }

int meshPeersHeard() { return peers.heard(millis()); }

int meshPeerList(MeshPeer *out, int max) {
  uint32_t now = millis();
  portENTER_CRITICAL(&dataMux);
  int n = peers.list(out, max, now);
  portEXIT_CRITICAL(&dataMux);
  return n;
}
