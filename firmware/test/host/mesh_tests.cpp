// Host unit tests for firmware/src/meshcore.h: the packet rules, message log and nearby-board table that
// mesh.cpp runs behind the radio.
#include <cstddef>
#include <cstring>

#include "host_check.h"
#include "meshcore.h"

static const char ME[] = "Me";

static void packetLayoutMatchesTheRadioFormat() {
  // Boards on older firmware read these bytes, so the layout must not move.
  // The numbers are written out, not built from MESH_NAME_LEN and MESH_TEXT_LEN: a change to either
  // constant changes the packet, and a board on older firmware drops a packet of another size.
  CHECK(sizeof(MeshPkt) == 84);
  CHECK(offsetof(MeshPkt, magic) == 0);
  CHECK(offsetof(MeshPkt, ver) == 1);
  CHECK(offsetof(MeshPkt, ttl) == 2);
  CHECK(offsetof(MeshPkt, rsv) == 3);
  CHECK(offsetof(MeshPkt, id) == 4);
  CHECK(offsetof(MeshPkt, from) == 8);
  CHECK(offsetof(MeshPkt, text) == 20);
  CHECK(sizeof(MeshPkt::from) == 12);
  CHECK(sizeof(MeshPkt::text) == 64);
  CHECK(MESH_MAGIC == 0x53 && MESH_VER == 1 && MESH_VER_ACK == 2);
  CHECK(MESH_RSV_HELLO == 1 && MESH_RSV_ACK == 2);
}

static void sanitizeReplacesNonPrintableBytes() {
  char s[8] = {'a', '\n', (char)0xE0, 127, '~', ' ', 'z', 'q'};   // no terminator: the last byte is forced to 0
  meshSanitize(s, sizeof(s));
  CHECK_STR(s, "a???~ z");
  char full[4] = {'a', 'b', 'c', 'd'};
  meshSanitize(full, sizeof(full));
  CHECK_STR(full, "abc");
}

static void makeTextCutsAndCleans() {
  char longText[200];
  memset(longText, 'x', sizeof(longText) - 1);
  longText[sizeof(longText) - 1] = 0;
  MeshPkt p;
  meshMakeText(p, 0x1234, "A very long board name", longText);
  CHECK(p.magic == MESH_MAGIC && p.ver == MESH_VER && p.ttl == MESH_TTL && p.rsv == 0);
  CHECK(p.id == 0x1234);
  CHECK_STR(p.from, "A very long");     // 11 characters and the terminator
  CHECK(strlen(p.text) == MESH_TEXT_LEN - 1);
  meshMakeText(p, 1, "T\xC3\xA9st", "tab\there");
  CHECK_STR(p.from, "T??st");
  CHECK_STR(p.text, "tab?here");
}

static void keyDependsOnIdAndSender() {
  MeshPkt a, b;
  meshMakeText(a, 100, "Jim", "one");
  meshMakeText(b, 100, "Jim", "two");
  CHECK(meshKeyOf(a) == meshKeyOf(b));       // the text is not part of the key
  meshMakeText(b, 101, "Jim", "one");
  CHECK(meshKeyOf(a) != meshKeyOf(b));
  meshMakeText(b, 100, "Sam", "one");
  CHECK(meshKeyOf(a) != meshKeyOf(b));
  MeshPkt z;
  memset(&z, 0, sizeof(z));
  CHECK(meshKeyOf(z) != 0);                  // 0 marks an empty slot in the seen list
}

static void seenListForgetsAfterSixtyFourKeys() {
  MeshSeen seen = {};
  CHECK(!seen.before(7));
  seen.mark(7);
  CHECK(seen.before(7));
  for (uint32_t k = 0; k < SEEN_N - 1; k++) seen.mark(1001 + 2 * k);
  CHECK(seen.before(7));                     // 63 newer keys: still held
  seen.mark(5001);
  CHECK(!seen.before(7));                    // the 64th pushed it out
  CHECK(seen.before(5001));
}

static void classifyShowsNewMessageOnce() {
  MeshSeen seen = {};
  MeshPkt p;
  meshMakeText(p, 42, "Jim", "hello");
  MeshPkt copy = p;
  CHECK(meshClassify(copy, ME, seen) == MESH_RX_TEXT);
  copy = p;
  copy.ttl = 2;                              // the same message arriving again through a relay
  CHECK(meshClassify(copy, ME, seen) == MESH_RX_DROP);
}

static void classifyDropsForeignAndOwnPackets() {
  MeshSeen seen = {};
  MeshPkt p;
  meshMakeText(p, 1, "Jim", "hello");
  p.magic = 0x54;
  CHECK(meshClassify(p, ME, seen) == MESH_RX_DROP);
  meshMakeText(p, 2, "Jim", "hello");
  p.ver = 3;                                 // a protocol version this firmware does not know
  CHECK(meshClassify(p, ME, seen) == MESH_RX_DROP);
  meshMakeText(p, 3, ME, "my own echo");
  CHECK(meshClassify(p, ME, seen) == MESH_RX_DROP);
  CHECK(seen.before(meshKeyOf(p)));          // and it is remembered, so a relay of it is dropped as well
}

static void classifyCleansTextFromTheRadio() {
  MeshSeen seen = {};
  MeshPkt p;
  memset(&p, 'A', sizeof(p));                // no terminators anywhere
  p.magic = MESH_MAGIC; p.ver = MESH_VER; p.ttl = 3; p.rsv = 0;
  p.text[3] = 7;
  CHECK(meshClassify(p, ME, seen) == MESH_RX_TEXT);
  CHECK(strlen(p.from) == MESH_NAME_LEN - 1);
  CHECK(strlen(p.text) == MESH_TEXT_LEN - 1);
  CHECK(p.text[3] == '?');
}

static void classifyHello() {
  MeshSeen seen = {};
  MeshPkt h;
  meshMakeHello(h, 9, "Jim", false, 0, 0);
  CHECK(h.ttl == 1 && h.rsv == MESH_RSV_HELLO && h.text[0] == 0);
  MeshPkt copy = h;
  CHECK(meshClassify(copy, ME, seen) == MESH_RX_HELLO);
  copy = h;
  CHECK(meshClassify(copy, ME, seen) == MESH_RX_HELLO);   // hellos repeat: they are never filtered as seen
  meshMakeHello(h, 10, ME, false, 0, 0);
  CHECK(meshClassify(h, ME, seen) == MESH_RX_DROP);
}

static void classifyAck() {
  MeshSeen seen = {};
  MeshPkt a;
  meshMakeAck(a, 42, "Jim");
  CHECK(a.ver == MESH_VER_ACK && a.rsv == MESH_RSV_ACK && a.ttl == MESH_TTL && a.id == 42);
  MeshPkt copy = a;
  CHECK(meshClassify(copy, ME, seen) == MESH_RX_ACK);
  copy = a;
  CHECK(meshClassify(copy, ME, seen) == MESH_RX_DROP);    // the same reply through a second path
  meshMakeAck(a, 42, "Sam");
  CHECK(meshClassify(a, ME, seen) == MESH_RX_ACK);        // another board's reply to the same message
  meshMakeAck(a, 43, "Jim");
  a.rsv = 0;
  CHECK(meshClassify(a, ME, seen) == MESH_RX_DROP);
  meshMakeAck(a, 44, ME);
  CHECK(meshClassify(a, ME, seen) == MESH_RX_DROP);
}

static void ackDoesNotHideTheMessageItAnswers() {
  // A reply and the message it answers share an id. When the reply's sender also wrote the message, the
  // two have the same key, and whichever arrives second is dropped as a repeat.
  MeshSeen seen = {};
  MeshPkt text, ack;
  meshMakeText(text, 42, "Jim", "hello");
  meshMakeAck(ack, 42, "Sam");
  CHECK(meshKeyOf(text) != meshKeyOf(ack));
  CHECK(meshClassify(text, ME, seen) == MESH_RX_TEXT);
  CHECK(meshClassify(ack, ME, seen) == MESH_RX_ACK);
}

static void relayCountsDownHops() {
  MeshPkt p, out;
  meshMakeText(p, 5, "Jim", "hello");
  int hops = 0;
  while (meshRelayCopy(p, out)) { p = out; hops++; }
  CHECK(hops == MESH_TTL - 1);
  CHECK(p.ttl == 1);
  CHECK_STR(p.text, "hello");
  MeshPkt h;
  meshMakeHello(h, 1, "Jim", false, 0, 0);
  CHECK(!meshRelayCopy(h, out));             // hellos reach direct neighbours only
}

static void aRelayedPacketNeverGetsMoreHopsThanTheRule() {
  // A sender with its own radio code can put any hop count in a packet, up to 255.
  MeshPkt p, out;
  meshMakeText(p, 5, "Jim", "hello");
  p.ttl = 255;
  int hops = 0;
  while (meshRelayCopy(p, out)) { p = out; hops++; }
  CHECK(hops == MESH_TTL - 1);
}

static void helloCarriesPosition() {
  MeshPkt h;
  meshMakeHello(h, 1, "Jim", true, 51.50741, -0.12779);
  double la = 0, lo = 0;
  CHECK(meshHelloPos(h.text, la, lo));
  CHECK_NEAR(la, 51.50741, 1e-5);
  CHECK_NEAR(lo, -0.12779, 1e-5);
  meshMakeHello(h, 1, "Jim", true, -89.999999, 179.999999);    // widest text the position can take
  CHECK(strlen(h.text) < MESH_TEXT_LEN - 1);
  CHECK(meshHelloPos(h.text, la, lo));
  CHECK(!meshHelloPos("", la, lo));
  CHECK(!meshHelloPos("hello", la, lo));
  CHECK(!meshHelloPos("P12.5", la, lo));
  CHECK(!meshHelloPos("P91.0,10.0", la, lo));
  CHECK(!meshHelloPos("P10.0,181.0", la, lo));
}

static void logKeepsNewestTwelve() {
  MeshLog log = {};
  char text[16];
  for (int i = 1; i <= MESH_LOG + 3; i++) {
    snprintf(text, sizeof(text), "msg %d", i);
    log.add("Jim", text, false, 100 + i, 1000 * i);
  }
  CHECK(log.n == MESH_LOG);
  CHECK(log.seq == MESH_LOG + 3);
  CHECK(log.changes == MESH_LOG + 3);
  CHECK_STR(log.v[0].text, "msg 4");
  CHECK(log.v[0].seq == 4);
  CHECK_STR(log.v[MESH_LOG - 1].text, "msg 15");
  CHECK(log.v[MESH_LOG - 1].ms == 15000);
  CHECK(log.v[MESH_LOG - 1].id == 115);

  MeshMsg out[4];
  uint32_t latest = 0;
  CHECK(log.snapshot(out, 4, &latest) == 4);
  CHECK(latest == 15);
  CHECK(out[0].seq == 12 && out[3].seq == 15);
  MeshMsg all[MESH_LOG + 2];
  CHECK(log.snapshot(all, MESH_LOG + 2, nullptr) == MESH_LOG);
}

static void logCutsLongNamesAndText() {
  MeshLog log = {};
  char longText[200];
  memset(longText, 'y', sizeof(longText) - 1);
  longText[sizeof(longText) - 1] = 0;
  log.add("A very long board name", longText, true, 1, 0);
  CHECK(strlen(log.v[0].from) == MESH_NAME_LEN - 1);
  CHECK(strlen(log.v[0].text) == MESH_TEXT_LEN - 1);
  CHECK(log.v[0].mine);
}

static void ackCountsEachBoardOnce() {
  MeshLog log = {};
  log.add("Jim", "theirs", false, 50, 0);
  log.add(ME, "mine", true, 51, 0);
  uint32_t before = log.changes;
  log.noteAck(50, "Sam");                    // a reply for a message we did not send
  log.noteAck(99, "Sam");                    // a reply for a message we do not hold
  CHECK(log.changes == before);
  log.noteAck(51, "Sam");
  log.noteAck(51, "Sam");
  log.noteAck(51, "Jim");
  CHECK(log.v[1].ackN == 2);
  CHECK(!strcmp(log.v[1].ack[0], "Sam") && !strcmp(log.v[1].ack[1], "Jim"));
  CHECK(log.changes == before + 2);
  CHECK(log.v[0].ackN == 0);
}

static void ackKeepsSixNamesAndStopsAt250() {
  MeshLog log = {};
  log.add(ME, "mine", true, 7, 0);
  log.add("Jim", "the next message", false, 8, 0);
  char who[MESH_NAME_LEN];
  for (int i = 0; i < 300; i++) {
    snprintf(who, sizeof(who), "B%d", i);
    log.noteAck(7, who);
  }
  CHECK(log.v[0].ackN == 250);               // the count is one byte: it must not wrap round to 0
  CHECK_STR(log.v[0].ack[0], "B0");
  CHECK_STR(log.v[0].ack[MESH_ACK_NAMES - 1], "B5");
  CHECK_STR(log.v[1].from, "Jim");      // the message after it in the log was not written over
  CHECK_STR(log.v[1].text, "the next message");
}

static void peersAreListedStrongestFirst() {
  MeshPeers peers = {};
  peers.note("Relay", 0, 1000);              // only heard through another board: no signal reading
  peers.note("Far", -84, 1000);
  peers.note("Near", -52, 1000);
  peers.note("Mid", -71, 1000);
  MeshPeer out[MESH_PEERS];
  CHECK(peers.list(out, MESH_PEERS, 3000) == 4);
  CHECK(!strcmp(out[0].name, "Near") && !strcmp(out[1].name, "Mid"));
  CHECK(!strcmp(out[2].name, "Far") && !strcmp(out[3].name, "Relay"));
  CHECK(out[0].ageS == 2);
  CHECK(!out[0].hasPos);
  CHECK(peers.list(out, 2, 3000) == 2);      // a short list stays inside the array it was given
  CHECK(peers.heard(3000) == 4);
}

static void peersDropOutAfterTwoMinutes() {
  MeshPeers peers = {};
  peers.note("Jim", -60, 1000);
  peers.note("Sam", -60, 100000);
  MeshPeer out[MESH_PEERS];
  CHECK(peers.heard(1000 + HEARD_MS - 1) == 2);
  CHECK(peers.heard(1000 + HEARD_MS) == 1);
  CHECK(peers.list(out, MESH_PEERS, 1000 + HEARD_MS) == 1);
  CHECK_STR(out[0].name, "Sam");
}

static void peerSignalIsSmoothed() {
  MeshPeers peers = {};
  peers.note("Jim", -60, 0);
  peers.note("Jim", -80, 10);
  MeshPeer out[1];
  peers.list(out, 1, 20);
  CHECK(out[0].rssi == -65);                 // three parts old, one part new
  peers.note("Jim", 0, 30);                  // heard through a relay: keeps the last reading
  peers.list(out, 1, 40);
  CHECK(out[0].rssi == -65);
}

static void peerPositionGoesStale() {
  MeshPeers peers = {};
  peers.note("Jim", -60, 1000, true, 51.5, -0.5);
  peers.note("Jim", -60, 50000);             // a later hello with no position keeps the old one
  MeshPeer out[1];
  peers.list(out, 1, 60000);
  CHECK(out[0].hasPos);
  CHECK_NEAR(out[0].lat, 51.5, 1e-9);
  CHECK_NEAR(out[0].lon, -0.5, 1e-9);
  CHECK(out[0].posAgeS == 59);
  peers.note("Jim", -60, 1000 + POS_STALE_MS);
  peers.list(out, 1, 1000 + POS_STALE_MS);
  CHECK(!out[0].hasPos);
}

static void ninthPeerReplacesTheOldest() {
  MeshPeers peers = {};
  char name[MESH_NAME_LEN];
  for (int i = 0; i < MESH_PEERS; i++) {
    snprintf(name, sizeof(name), "B%d", i);
    peers.note(name, -60, 1000 + 100 * i);
  }
  peers.note("B0", -60, 5000);               // B0 is fresh again, so B1 is now the oldest
  peers.note("New", -60, 6000);
  MeshPeer out[MESH_PEERS];
  int n = peers.list(out, MESH_PEERS, 6000);
  CHECK(n == MESH_PEERS);
  bool hasNew = false, hasB0 = false, hasB1 = false;
  for (int i = 0; i < n; i++) {
    if (!strcmp(out[i].name, "New")) hasNew = true;
    if (!strcmp(out[i].name, "B0")) hasB0 = true;
    if (!strcmp(out[i].name, "B1")) hasB1 = true;
  }
  CHECK(hasNew && hasB0 && !hasB1);
}

static void distanceAndBars() {
  CHECK(meshDistanceM(0) == -1);             // 0 = no signal reading
  CHECK_NEAR(meshDistanceM(MESH_RSSI_1M), 1.0, 1e-4);
  CHECK_NEAR(meshDistanceM(-72), 10.0, 1e-3);
  CHECK_NEAR(meshDistanceM(-97), 100.0, 1e-2);
  CHECK(meshDistanceM(-60) < meshDistanceM(-61));
  CHECK(meshBars(0) == 0);
  CHECK(meshBars(-40) == 4 && meshBars(-55) == 4);
  CHECK(meshBars(-56) == 3 && meshBars(-65) == 3);
  CHECK(meshBars(-66) == 2 && meshBars(-75) == 2);
  CHECK(meshBars(-76) == 1 && meshBars(-85) == 1);
  CHECK(meshBars(-86) == 0);
}

static const Test TESTS[] = {
  {"mesh: packet layout is the radio format", packetLayoutMatchesTheRadioFormat},
  {"mesh: sanitize replaces bytes outside printable ASCII", sanitizeReplacesNonPrintableBytes},
  {"mesh: a sent message is cut to size and cleaned", makeTextCutsAndCleans},
  {"mesh: packet key covers id and sender", keyDependsOnIdAndSender},
  {"mesh: seen list holds the last 64 keys", seenListForgetsAfterSixtyFourKeys},
  {"mesh: a new message is shown once", classifyShowsNewMessageOnce},
  {"mesh: foreign, unknown-version and own packets are dropped", classifyDropsForeignAndOwnPackets},
  {"mesh: text from the radio is ended and cleaned", classifyCleansTextFromTheRadio},
  {"mesh: hello pings", classifyHello},
  {"mesh: 'got it' replies", classifyAck},
  {"mesh: a reply does not hide the message it answers", ackDoesNotHideTheMessageItAnswers},
  {"mesh: relay counts down hops", relayCountsDownHops},
  {"mesh: hello carries a position", helloCarriesPosition},
  {"mesh log: keeps the newest 12", logKeepsNewestTwelve},
  {"mesh log: long names and text are cut", logCutsLongNamesAndText},
  {"mesh log: a reply counts once per board", ackCountsEachBoardOnce},
  {"mesh log: 6 reply names kept, count stops at 250", ackKeepsSixNamesAndStopsAt250},
  {"mesh peers: strongest first, relayed last", peersAreListedStrongestFirst},
  {"mesh peers: gone after 2 minutes", peersDropOutAfterTwoMinutes},
  {"mesh peers: signal is smoothed", peerSignalIsSmoothed},
  {"mesh peers: position goes stale after 90 s", peerPositionGoesStale},
  {"mesh peers: a 9th board replaces the oldest", ninthPeerReplacesTheOldest},
  {"mesh: distance and signal bars", distanceAndBars},
  {"mesh: a relayed packet never gets more hops than the rule", aRelayedPacketNeverGetsMoreHopsThanTheRule},
};

int main() { return runTests(TESTS); }
