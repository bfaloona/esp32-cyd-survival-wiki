// Host unit tests for firmware/src/meshauth.h: the group key of the mesh and the tag that travels with
// each packet (mesh.cpp seals what it sends and opens what it receives).
#include "host_check.h"
#include "meshauth.h"
#include <string>

static std::string hex(const uint8_t *b, size_t n) {
  static const char d[] = "0123456789abcdef";
  std::string s;
  for (size_t i = 0; i < n; i++) { s += d[b[i] >> 4]; s += d[b[i] & 15]; }
  return s;
}

static std::string sha(const std::string &m) {
  uint8_t out[32];
  Sha256 s;
  s.add(m.data(), m.size());
  s.finish(out);
  return hex(out, 32);
}

static std::string pattern(size_t n) {
  std::string m;
  for (size_t i = 0; i < n; i++) m += (char)((i * 7 + 1) & 0xff);
  return m;
}

static void sha256GivesThePublishedValues() {
  CHECK(sha("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  CHECK(sha("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  // Lengths round the block size of 64, where the padding changes shape. Values from Python's hashlib.
  CHECK(sha(pattern(55)) == "16fa57a0a3423a715d594516339f36189d6b5f93754a9714fef202616a9fabfe");
  CHECK(sha(pattern(56)) == "c37b44e5f1b18554b36966f4f8e08bfbf3164c4b6c10374d12d89850892073c5");
  CHECK(sha(pattern(64)) == "66bd4633ed6f71c4ecfa4763bf7ba1c8ec7612de9aa6c0578a7b675207c71e0b");
  CHECK(sha(pattern(119)) == "a3ed307b730fa77c07531300c6e4a282330011d4d4caf6bb7b63ae05950f4b66");
}

static std::string mac(const std::string &key, const std::string &msg) {
  uint8_t out[32];
  hmacSha256((const uint8_t *)key.data(), key.size(), msg.data(), msg.size(), out);
  return hex(out, 32);
}

static void hmacGivesThePublishedValues() {
  // RFC 4231, test cases 1, 2 and 6
  CHECK(mac(std::string(20, '\x0b'), "Hi There") == "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7");
  CHECK(mac("Jefe", "what do ya want for nothing?") == "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");
  CHECK(mac(std::string(131, '\xaa'), "Test Using Larger Than Block-Size Key - Hash Key First") ==
        "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54");
}

static void theKeyIsMadeWithPbkdf2() {
  // Values from Python's hashlib.pbkdf2_hmac('sha256', ...)
  uint8_t out[32];
  pbkdf2Sha256("password", 8, "salt", 4, 1, out);
  CHECK(hex(out, 32) == "120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b");
  pbkdf2Sha256("password", 8, "salt", 4, 2, out);
  CHECK(hex(out, 32) == "ae4d0c95af6b46d32d0adff928f06dd02a303f8ef3c251dfd6e2d85a95474c43");
  MeshAuth a;
  a.setKey("blue heron 42", 13);
  CHECK(hex(a.key, 32) == "f4a58c23b84f54f9b3db659d1ef21f3fdf7d814cc1f682edab170091701c1600");
  CHECK(MESH_KEY_ROUNDS >= 1000);
}

static MeshAuth keyed(const char *text) {
  MeshAuth a;
  a.setKey(text, strlen(text));
  return a;
}

static MeshPkt textPkt() {
  MeshPkt p;
  meshMakeText(p, 0x1234, "Ann", "HELP lost at the ridge");
  return p;
}

static void withNoKeyNothingChanges() {
  MeshAuth a;
  uint8_t frame[MESH_FRAME_MAX];
  MeshPkt p = textPkt(), q;
  CHECK(a.state == MESH_KEY_NONE);
  CHECK(a.seal(p, frame) == sizeof(MeshPkt));           // the same 84 bytes as older firmware sends
  CHECK(memcmp(frame, &p, sizeof(p)) == 0);
  CHECK(a.open(frame, sizeof(MeshPkt), q));
  CHECK(memcmp(&p, &q, sizeof(p)) == 0);
  CHECK(!a.open(frame, sizeof(MeshPkt) - 1, q));
  CHECK(!a.open(frame, MESH_FRAME_MAX, q));             // a sealed packet: this board cannot check it
}

static void aSealedPacketOpensWithTheSameKey() {
  MeshAuth a = keyed("blue heron 42"), b = keyed("blue heron 42");
  uint8_t frame[MESH_FRAME_MAX];
  MeshPkt p = textPkt(), q;
  CHECK(a.seal(p, frame) == MESH_FRAME_MAX);
  CHECK(b.open(frame, MESH_FRAME_MAX, q));
  CHECK(memcmp(&p, &q, sizeof(p)) == 0);
}

static void aPacketWithNoTagOrAWrongTagIsDropped() {
  MeshAuth a = keyed("blue heron 42");
  uint8_t frame[MESH_FRAME_MAX];
  MeshPkt p = textPkt(), q;
  CHECK(!a.open((const uint8_t *)&p, sizeof(p), q));    // from a radio with no key: any name could be in it
  keyed("blue heron 43").seal(p, frame);
  CHECK(!a.open(frame, MESH_FRAME_MAX, q));             // another group's key
  a.seal(p, frame);
  frame[sizeof(MeshPkt)] ^= 1;
  CHECK(!a.open(frame, MESH_FRAME_MAX, q));             // one bit of the tag
  frame[sizeof(MeshPkt)] ^= 1;
  frame[MESH_FRAME_MAX - 1] ^= 0x80;
  CHECK(!a.open(frame, MESH_FRAME_MAX, q));             // the last bit of the tag
}

static void everyByteButTheHopCountIsCovered() {
  MeshAuth a = keyed("blue heron 42");
  uint8_t frame[MESH_FRAME_MAX];
  MeshPkt p = textPkt(), q;
  a.seal(p, frame);
  int taken = 0;
  for (size_t i = 0; i < sizeof(MeshPkt); i++) {
    frame[i] ^= 1;
    if (a.open(frame, MESH_FRAME_MAX, q)) taken++;
    frame[i] ^= 1;
  }
  CHECK(taken == 1);                                    // only a change of the hop count passes
  frame[offsetof(MeshPkt, ttl)] ^= 1;
  CHECK(a.open(frame, MESH_FRAME_MAX, q));
}

static void aRelayedCopyStillOpens() {
  // Each relay lowers the hop count and seals the packet again with the group key.
  MeshAuth a = keyed("blue heron 42");
  uint8_t first[MESH_FRAME_MAX], second[MESH_FRAME_MAX];
  MeshPkt p = textPkt(), out, q;
  a.seal(p, first);
  CHECK(meshRelayCopy(p, out));
  a.seal(out, second);
  CHECK(a.open(second, MESH_FRAME_MAX, q));
  CHECK(q.ttl == p.ttl - 1);
  CHECK(memcmp(first + sizeof(MeshPkt), second + sizeof(MeshPkt), MESH_TAG_LEN) == 0);   // the tag is the same
}

static void aShortKeyStopsTheMeshAndIsNotNoKey() {
  // The same mistake as a short Wi-Fi password: the user asked for a key, so "no key" is the wrong result.
  MeshAuth a = keyed("abc");
  uint8_t frame[MESH_FRAME_MAX];
  MeshPkt p = textPkt(), q;
  CHECK(a.state == MESH_KEY_SHORT);
  CHECK(a.seal(p, frame) == 0);
  CHECK(!a.open((const uint8_t *)&p, sizeof(p), q));
  CHECK(keyed("1234567").state == MESH_KEY_SHORT);
  CHECK(keyed("12345678").state == MESH_KEY_SET);
  CHECK(keyed("").state == MESH_KEY_NONE);
}

static void aNewKeyReplacesTheOldOne() {
  MeshAuth a = keyed("blue heron 42");
  uint8_t frame[MESH_FRAME_MAX];
  MeshPkt p = textPkt(), q;
  a.seal(p, frame);
  a.setKey("", 0);
  CHECK(a.state == MESH_KEY_NONE);
  CHECK(!a.open(frame, MESH_FRAME_MAX, q));
  a.setKey("blue heron 42", 13);
  CHECK(a.open(frame, MESH_FRAME_MAX, q));
}

static const Test TESTS[] = {
  {"mesh key: SHA-256 gives the published values", sha256GivesThePublishedValues},
  {"mesh key: HMAC-SHA256 gives the published values", hmacGivesThePublishedValues},
  {"mesh key: the radio key is made with PBKDF2", theKeyIsMadeWithPbkdf2},
  {"mesh key: with no key nothing changes", withNoKeyNothingChanges},
  {"mesh key: a sealed packet opens with the same key", aSealedPacketOpensWithTheSameKey},
  {"mesh key: a packet with no tag or a wrong tag is dropped", aPacketWithNoTagOrAWrongTagIsDropped},
  {"mesh key: every byte but the hop count is covered", everyByteButTheHopCountIsCovered},
  {"mesh key: a relayed copy still opens", aRelayedCopyStillOpens},
  {"mesh key: a short key stops the mesh and is not \"no key\"", aShortKeyStopsTheMeshAndIsNotNoKey},
  {"mesh key: a new key replaces the old one", aNewKeyReplacesTheOldOne},
};

int main() { return runTests(TESTS); }
