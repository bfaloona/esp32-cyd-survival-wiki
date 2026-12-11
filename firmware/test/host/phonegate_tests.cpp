// Host unit tests for firmware/src/phonegate.h: which phone on the hotspot may set the board's position
// (gps.cpp, the /api/pos handler in web.cpp).
#include "host_check.h"
#include "phonegate.h"

static const uint32_t ANN = 0x0204A8C0, BOB = 0x0304A8C0;   // two phone addresses

// A phone that behaves like the map page: it keeps the key the board gave it and sends it with each post.
#include <map>
static std::map<uint32_t, uint32_t> keys;
static uint32_t nextKey = 1000;
static PhonePost post(PhoneGate &g, uint32_t addr, uint32_t nowMs) {
  uint32_t give = 0;
  PhonePost r = g.post(addr, keys[addr], nowMs, ++nextKey, &give);
  if (give) keys[addr] = give;
  return r;
}

static void aNewPhoneIsNotTrustedUntilTheBoardAllowsIt() {
  PhoneGate g;
  CHECK(post(g, ANN, 1000) == PHONE_ASK);               // the board must ask its user
  CHECK(g.asking(1000) == ANN);
  CHECK(post(g, ANN, 5000) == PHONE_ASK);               // still waiting: nothing is accepted
  g.answer(g.asker, true, 6000, g.code());
  CHECK(g.asking(6000) == 0);
  CHECK(post(g, ANN, 7000) == PHONE_OK);
}

static void aRefusedPhoneStaysRefusedForAWhile() {
  PhoneGate g;
  CHECK(post(g, ANN, 1000) == PHONE_ASK);
  g.answer(g.asker, false, 2000, g.code());
  CHECK(post(g, ANN, 3000) == PHONE_NO);
  CHECK(g.asking(3000) == 0);                          // and the board is not asked again
  CHECK(post(g, ANN, 2000 + PHONE_REFUSE_MS - 1) == PHONE_NO);
  CHECK(post(g, ANN, 2000 + PHONE_REFUSE_MS + 1) == PHONE_ASK);
}

static void onlyOnePhoneIsTheSourceAtATime() {
  PhoneGate g;
  post(g, ANN, 1000);
  g.answer(g.asker, true, 2000, g.code());
  CHECK(post(g, ANN, 3000) == PHONE_OK);
  CHECK(post(g, BOB, 4000) == PHONE_NO);                // a second phone cannot take over or make the position jump
  CHECK(g.asking(4000) == 0);
  CHECK(post(g, ANN, 5000) == PHONE_OK);
}

static void aSecondPhoneCannotAnswerOrReplaceTheQuestion() {
  PhoneGate g;
  CHECK(post(g, ANN, 1000) == PHONE_ASK);
  CHECK(post(g, BOB, 2000) == PHONE_NO);                // one question at a time
  CHECK(g.asking(2000) == ANN);
  g.answer(g.asker, true, 3000, g.code());
  CHECK(post(g, BOB, 4000) == PHONE_NO);
  CHECK(post(g, ANN, 4000) == PHONE_OK);
}

static void theAllowedPhoneLosesItsPlaceWhenItStopsPosting() {
  PhoneGate g;
  post(g, ANN, 1000);
  g.answer(g.asker, true, 2000, g.code());
  CHECK(post(g, ANN, 2000 + PHONE_KEEP_MS) == PHONE_OK);              // each post renews it
  CHECK(post(g, ANN, 2000 + 2 * PHONE_KEEP_MS) == PHONE_OK);
  uint32_t later = 2000 + 3 * PHONE_KEEP_MS + 1;
  CHECK(post(g, BOB, later) == PHONE_ASK);                            // ANN went quiet: BOB may ask
  CHECK(post(g, ANN, later) == PHONE_NO);
}

static void theQuestionStaysWhileThePhoneKeepsPosting() {
  // The board may be asleep, and a sleeping board shows no question: the phone must not lose its turn for that.
  PhoneGate g;
  uint32_t t = 1000;
  for (int i = 0; i < 20; i++, t += 15000) CHECK(post(g, ANN, t) == PHONE_ASK);
  CHECK(g.asking(t) == ANN);
  g.answer(g.asker, true, t, g.code());
  CHECK(post(g, ANN, t + 1) == PHONE_OK);
}

static void theQuestionGoesAwayWhenThePhoneStopsPosting() {
  PhoneGate g;
  CHECK(post(g, ANN, 1000) == PHONE_ASK);
  CHECK(g.asking(1000 + PHONE_ASK_MS - 1) == ANN);
  CHECK(g.asking(1000 + PHONE_ASK_MS + 1) == 0);
  g.answer(ANN, true, 1000 + PHONE_ASK_MS + 2, g.code());             // a late tap allows nothing
  CHECK(post(g, ANN, 1000 + PHONE_ASK_MS + 3) == PHONE_ASK);          // the phone has to ask again
}

static void severalRefusedPhonesAllStayRefused() {
  // One refusal slot would let two phones take turns to bring the question back.
  PhoneGate g;
  uint32_t t = 1000;
  for (uint32_t a = 1; a <= PHONE_REFUSED_MAX; a++, t += PHONE_QUIET_MS + 1) {
    CHECK(post(g, a, t) == PHONE_ASK);
    g.answer(g.asker, false, t, g.code());
  }
  for (uint32_t a = 1; a <= PHONE_REFUSED_MAX; a++) CHECK(post(g, a, t) == PHONE_NO);
  CHECK(g.asking(t) == 0);
  CHECK(post(g, ANN, t) == PHONE_ASK);                  // one more refusal than there are slots:
  g.answer(g.asker, false, t, g.code());
  CHECK(post(g, ANN, t + 1) == PHONE_NO);               // the new one is kept,
  CHECK(post(g, 1, t + PHONE_QUIET_MS + 2) == PHONE_ASK);   // and the oldest is forgotten
}

static void anAnswerCountsOnlyForThePhoneTheScreenShowed() {
  // The first phone goes away and a second takes the question just before the user taps Allow.
  PhoneGate g;
  CHECK(post(g, ANN, 1000) == PHONE_ASK);
  uint32_t t = 1000 + PHONE_ASK_MS + 1;
  CHECK(post(g, BOB, t) == PHONE_ASK);
  g.answer(ANN, true, t + 1, g.code());                          // the screen still showed ANN
  CHECK(post(g, BOB, t + 2) == PHONE_ASK);              // BOB is not allowed by that tap
  CHECK(post(g, ANN, t + 2) == PHONE_NO);
}

static void aCopiedAddressIsNotEnough() {
  // Any device on the hotspot can give itself the allowed phone's address. It does not have the key.
  PhoneGate g;
  CHECK(post(g, ANN, 1000) == PHONE_ASK);
  g.answer(ANN, true, 2000, g.code());
  uint32_t give = 7;
  CHECK(g.post(ANN, 0, 3000, 556, &give) == PHONE_NO);  // no place after the Allow,
  CHECK(give == 0);                                    // and no key
  CHECK(g.post(ANN, 555, 3000, 557, &give) == PHONE_NO);
  CHECK(give == 0);
  CHECK(post(g, ANN, 4000) == PHONE_OK);               // the real phone still has its place
}

static void aPhoneThatLostItsKeyGetsANewOneWhileTheBoardAsks() {
  // A reply can be lost on the way, and a new browser tab has no key. Without a new key the board would
  // ask about a phone that can never use the Allow, and no other phone could ask.
  PhoneGate g;
  uint32_t give = 0;
  CHECK(g.post(ANN, 0, 1000, 4242, &give) == PHONE_ASK);
  CHECK(g.post(ANN, 0, 2000, 4243, &give) == PHONE_ASK);   // the first reply did not arrive
  CHECK(give == 4243);
  CHECK(g.asking(2000) == ANN);                            // the same question stays on the board
  g.answer(ANN, true, 3000, g.code());
  CHECK(g.post(ANN, 4242, 4000, 4244, &give) == PHONE_NO); // the old key is dead
  CHECK(g.post(ANN, 4243, 4000, 4244, &give) == PHONE_OK);
  CHECK(give == 0);
}

static void anAllowCountsOnlyForTheCodeTheUserCompared() {
  // A device that copies the asking phone's address gets a new key, and the real phone's key is then
  // dead. The code on the board changes with the key, so it no longer fits the code on the real phone.
  PhoneGate g;
  uint32_t give = 0;
  CHECK(g.post(ANN, 0, 1000, 4242, &give) == PHONE_ASK);
  uint32_t shown = g.code();
  CHECK(shown == PhoneGate::codeOf(4242));             // the phone works out the same code from its key
  CHECK(shown >= 100 && shown <= 999);
  CHECK(g.post(ANN, 0, 1500, 5000, &give) == PHONE_ASK);   // the copy
  CHECK(g.code() != shown);
  g.answer(ANN, true, 2000, shown);                    // a tap on the screen as it was drawn
  CHECK(g.asking(2000) == ANN);                        // is not an Allow
  CHECK(g.post(ANN, 5000, 2500, 5001, &give) == PHONE_ASK);
  g.answer(ANN, true, 3000, g.code());
  CHECK(g.post(ANN, 5000, 3500, 5001, &give) == PHONE_OK);
}

static void aRefusalNeedsNoCode() {
  PhoneGate g;
  CHECK(post(g, ANN, 1000) == PHONE_ASK);
  g.answer(ANN, false, 2000, 0);
  CHECK(g.asking(2000) == 0);
  CHECK(post(g, ANN, 3000) == PHONE_NO);
}

static void aPhoneWithTheRightKeyGetsNoNewOne() {
  PhoneGate g;
  uint32_t give = 0;
  CHECK(g.post(ANN, 0, 1000, 4242, &give) == PHONE_ASK);
  CHECK(give == 4242);
  CHECK(g.post(ANN, 4242, 2000, 4243, &give) == PHONE_ASK);
  CHECK(give == 0);
}

static void aRefusalGivesTheBoardAPause() {
  // A device with many addresses must not bring the question back right after each Refuse.
  PhoneGate g;
  CHECK(post(g, ANN, 1000) == PHONE_ASK);
  g.answer(ANN, false, 2000, g.code());
  CHECK(post(g, BOB, 2001) == PHONE_NO);
  CHECK(g.asking(2001) == 0);
  CHECK(post(g, BOB, 2000 + PHONE_QUIET_MS - 1) == PHONE_NO);
  CHECK(post(g, BOB, 2000 + PHONE_QUIET_MS + 1) == PHONE_ASK);
}

static void resetForgetsEveryPhone() {
  PhoneGate g;
  post(g, ANN, 1000);
  g.answer(g.asker, true, 2000, g.code());
  CHECK(post(g, ANN, 3000) == PHONE_OK);
  g.reset();
  CHECK(post(g, ANN, 4000) == PHONE_ASK);               // the allowed phone has to ask again
}

static void theClockWrapDoesNotBreakTheRules() {
  PhoneGate g;
  uint32_t t = 0xFFFFFF00u;                            // just before millis() wraps to 0
  post(g, ANN, t);
  g.answer(g.asker, true, t + 10, g.code());
  CHECK(post(g, ANN, t + 0x200) == PHONE_OK);           // after the wrap
  CHECK(post(g, BOB, t + 0x300) == PHONE_NO);
}

static void addressZeroIsNeverAllowed() {
  PhoneGate g;
  CHECK(post(g, 0, 1000) == PHONE_NO);                  // 0 means "no phone" inside the gate
  g.answer(g.asker, true, 2000, g.code());
  CHECK(post(g, 0, 3000) == PHONE_NO);
}

static const Test TESTS[] = {
  {"phone gate: a new phone is not trusted until the board allows it", aNewPhoneIsNotTrustedUntilTheBoardAllowsIt},
  {"phone gate: a refused phone stays refused for a while", aRefusedPhoneStaysRefusedForAWhile},
  {"phone gate: only one phone is the source at a time", onlyOnePhoneIsTheSourceAtATime},
  {"phone gate: a second phone cannot answer or replace the question", aSecondPhoneCannotAnswerOrReplaceTheQuestion},
  {"phone gate: the allowed phone loses its place when it stops posting", theAllowedPhoneLosesItsPlaceWhenItStopsPosting},
  {"phone gate: the question stays while the phone keeps posting", theQuestionStaysWhileThePhoneKeepsPosting},
  {"phone gate: the question goes away when the phone stops posting", theQuestionGoesAwayWhenThePhoneStopsPosting},
  {"phone gate: several refused phones all stay refused", severalRefusedPhonesAllStayRefused},
  {"phone gate: an answer counts only for the phone the screen showed", anAnswerCountsOnlyForThePhoneTheScreenShowed},
  {"phone gate: a copied address is not enough", aCopiedAddressIsNotEnough},
  {"phone gate: a phone that lost its key gets a new one while the board asks", aPhoneThatLostItsKeyGetsANewOneWhileTheBoardAsks},
  {"phone gate: an Allow counts only for the code the user compared", anAllowCountsOnlyForTheCodeTheUserCompared},
  {"phone gate: a refusal needs no code", aRefusalNeedsNoCode},
  {"phone gate: a phone with the right key gets no new one", aPhoneWithTheRightKeyGetsNoNewOne},
  {"phone gate: a refusal gives the board a pause", aRefusalGivesTheBoardAPause},
  {"phone gate: reset forgets every phone", resetForgetsEveryPhone},
  {"phone gate: the clock wrap does not break the rules", theClockWrapDoesNotBreakTheRules},
  {"phone gate: address 0 is never allowed", addressZeroIsNeverAllowed},
};

int main() { return runTests(TESTS); }
