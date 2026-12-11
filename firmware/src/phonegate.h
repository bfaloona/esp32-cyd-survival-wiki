// Which phone on the hotspot may set the board's position (/api/pos), with no Arduino or network code, so
// it also builds for the host tests (firmware/test/host). gps.cpp holds one gate behind a lock.
//
// The hotspot is open by default, so a position post proves nothing about who sent it. The rule: the
// board's user allows one phone on the board's screen, and only that phone's positions are used until it
// stops posting. A phone is known by its network address and by a key that the board gave it.
#pragma once
#include <stdint.h>

#define PHONE_KEEP_MS   600000UL   // the allowed phone keeps its place this long after its last post (a phone in a pocket posts rarely)
#define PHONE_ASK_MS     60000UL   // a question goes away this long after the asking phone's last post
#define PHONE_REFUSE_MS 600000UL   // a refused phone cannot ask again for this long
#define PHONE_QUIET_MS   60000UL   // after a refusal no phone can ask for this long: a device with many addresses must not nag
#define PHONE_REFUSED_MAX 4        // refused phones remembered: with one, two phones could take turns to ask

enum PhonePost : uint8_t {
  PHONE_OK,    // use this position
  PHONE_ASK,   // not used: the board is asking its user about this phone
  PHONE_NO,    // not used: refused, or another phone has the place or the question
};

struct PhoneGate {
  uint32_t allowed = 0, allowedMs = 0;   // the phone whose positions are used, and its last post. 0 = none
  uint32_t asker = 0, askMs = 0;         // the phone the board is asking about, and its last post
  struct { uint32_t addr, ms; } refused[PHONE_REFUSED_MAX] = {};   // phones the user refused, and when. addr 0 = free
  uint8_t refusedNext = 0;               // the slot the next refusal goes in (the oldest)
  uint32_t secret = 0;                   // the key of the asking or allowed phone
  bool quiet = false;                    // no new question for PHONE_QUIET_MS after a refusal
  uint32_t quietMs = 0;

  // Signed ages: the web task and the main task both pass millis(), so a time can be 1 ms "before" a stored one.
  static bool older(uint32_t nowMs, uint32_t thenMs, uint32_t limitMs) { return (int32_t)(nowMs - thenMs) > (int32_t)limitMs; }

  void expire(uint32_t nowMs) {
    if (allowed && older(nowMs, allowedMs, PHONE_KEEP_MS)) allowed = 0;
    if (asker && older(nowMs, askMs, PHONE_ASK_MS)) asker = 0;
    if (quiet && older(nowMs, quietMs, PHONE_QUIET_MS)) quiet = false;
    for (auto &r : refused) if (r.addr && older(nowMs, r.ms, PHONE_REFUSE_MS)) r.addr = 0;
  }

  bool isRefused(uint32_t addr) const {
    for (auto &r : refused) if (r.addr == addr) return true;
    return false;
  }

  // A phone at `addr` posted a position with the key it holds (0 = none). `fresh` is a new random key,
  // not 0. *give is set to the key the phone must send from now on, or to 0: a phone gets a key only
  // while the board asks about it, so a device that copies the address after the Allow does not get it.
  PhonePost post(uint32_t addr, uint32_t key, uint32_t nowMs, uint32_t fresh, uint32_t *give) {
    *give = 0;
    expire(nowMs);
    if (!addr) return PHONE_NO;
    if (allowed) {
      if (addr != allowed || key != secret) return PHONE_NO;
      allowedMs = nowMs;
      return PHONE_OK;
    }
    if (asker) {
      if (addr != asker) return PHONE_NO;
      // A wrong key here is most often the asking phone itself: the reply with its key was lost, or its
      // user opened a new tab. It gets a new key, or the board would ask about a phone that can never use
      // the Allow. A device that copies the address gets a key this way too, so the board and the phone
      // both show code(), which changes with the key: the user allows only the code on their own phone.
      if (key != secret) *give = secret = fresh ? fresh : 1;
      askMs = nowMs;                     // the question stays for as long as the phone keeps asking
      return PHONE_ASK;
    }
    if (isRefused(addr) || quiet) return PHONE_NO;
    asker = addr;
    askMs = nowMs;
    *give = secret = fresh ? fresh : 1;
    return PHONE_ASK;
  }

  // The 3 digits a phone with key `key` shows, and the board shows for the key of the asking phone.
  static uint32_t codeOf(uint32_t key) { return key % 900 + 100; }
  uint32_t code() const { return asker ? codeOf(secret) : 0; }

  // The phone the board should ask its user about now, 0 when there is none.
  uint32_t asking(uint32_t nowMs) {
    expire(nowMs);
    return asker;
  }

  // The user tapped Allow or Refuse on the board for the phone at `addr`. A question that the user left on the screen also counts
  // as a refusal, so that it does not come back at once.
  // `shownCode` is the code the screen showed: an Allow counts only for the key the user compared.
  void answer(uint32_t addr, bool allow, uint32_t nowMs, uint32_t shownCode) {
    expire(nowMs);
    if (!asker || addr != asker) return;   // the question on the screen was for a phone that has gone
    if (allow && shownCode != code()) return;   // the key changed after the screen was drawn
    if (allow) { allowed = asker; allowedMs = nowMs; }
    else {
      refused[refusedNext] = {asker, nowMs};
      refusedNext = (refusedNext + 1) % PHONE_REFUSED_MAX;
      quiet = true;
      quietMs = nowMs;
    }
    asker = 0;
  }

  // Forget every phone: the allowed one has to ask again.
  void reset() { *this = PhoneGate(); }
};
