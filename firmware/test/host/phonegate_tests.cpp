// Host unit tests for firmware/src/phonegate.h: which phone on the hotspot may set the board's position
// (gps.cpp, the /api/pos handler in web.cpp).
#include "host_check.h"
#include "phonegate.h"

static const uint32_t ANN = 0x0204A8C0, BOB = 0x0304A8C0;   // two phone addresses

static void aNewPhoneIsNotTrustedUntilTheBoardAllowsIt() {
  PhoneGate g;
  CHECK(g.post(ANN, 1000) == PHONE_ASK);               // the board must ask its user
  CHECK(g.asking(1000) == ANN);
  CHECK(g.post(ANN, 5000) == PHONE_ASK);               // still waiting: nothing is accepted
  g.answer(true, 6000);
  CHECK(g.asking(6000) == 0);
  CHECK(g.post(ANN, 7000) == PHONE_OK);
}

static void aRefusedPhoneStaysRefusedForAWhile() {
  PhoneGate g;
  CHECK(g.post(ANN, 1000) == PHONE_ASK);
  g.answer(false, 2000);
  CHECK(g.post(ANN, 3000) == PHONE_NO);
  CHECK(g.asking(3000) == 0);                          // and the board is not asked again
  CHECK(g.post(ANN, 2000 + PHONE_REFUSE_MS - 1) == PHONE_NO);
  CHECK(g.post(ANN, 2000 + PHONE_REFUSE_MS + 1) == PHONE_ASK);
}

static void onlyOnePhoneIsTheSourceAtATime() {
  PhoneGate g;
  g.post(ANN, 1000);
  g.answer(true, 2000);
  CHECK(g.post(ANN, 3000) == PHONE_OK);
  CHECK(g.post(BOB, 4000) == PHONE_NO);                // a second phone cannot take over or make the position jump
  CHECK(g.asking(4000) == 0);
  CHECK(g.post(ANN, 5000) == PHONE_OK);
}

static void aSecondPhoneCannotAnswerOrReplaceTheQuestion() {
  PhoneGate g;
  CHECK(g.post(ANN, 1000) == PHONE_ASK);
  CHECK(g.post(BOB, 2000) == PHONE_NO);                // one question at a time
  CHECK(g.asking(2000) == ANN);
  g.answer(true, 3000);
  CHECK(g.post(BOB, 4000) == PHONE_NO);
  CHECK(g.post(ANN, 4000) == PHONE_OK);
}

static void theAllowedPhoneLosesItsPlaceWhenItStopsPosting() {
  PhoneGate g;
  g.post(ANN, 1000);
  g.answer(true, 2000);
  CHECK(g.post(ANN, 2000 + PHONE_KEEP_MS) == PHONE_OK);              // each post renews it
  CHECK(g.post(ANN, 2000 + 2 * PHONE_KEEP_MS) == PHONE_OK);
  uint32_t later = 2000 + 3 * PHONE_KEEP_MS + 1;
  CHECK(g.post(BOB, later) == PHONE_ASK);                            // ANN went quiet: BOB may ask
  CHECK(g.post(ANN, later) == PHONE_NO);
}

static void anUnansweredQuestionLapses() {
  PhoneGate g;
  CHECK(g.post(ANN, 1000) == PHONE_ASK);
  CHECK(g.asking(1000 + PHONE_ASK_MS - 1) == ANN);
  CHECK(g.asking(1000 + PHONE_ASK_MS + 1) == 0);       // nobody answered: the question goes away
  g.answer(true, 1000 + PHONE_ASK_MS + 2);             // a late tap allows nothing
  CHECK(g.post(ANN, 1000 + PHONE_ASK_MS + 3) == PHONE_ASK);          // the phone has to ask again
}

static void theClockWrapDoesNotBreakTheRules() {
  PhoneGate g;
  uint32_t t = 0xFFFFFF00u;                            // just before millis() wraps to 0
  g.post(ANN, t);
  g.answer(true, t + 10);
  CHECK(g.post(ANN, t + 0x200) == PHONE_OK);           // after the wrap
  CHECK(g.post(BOB, t + 0x300) == PHONE_NO);
}

static void addressZeroIsNeverAllowed() {
  PhoneGate g;
  CHECK(g.post(0, 1000) == PHONE_NO);                  // 0 means "no phone" inside the gate
  g.answer(true, 2000);
  CHECK(g.post(0, 3000) == PHONE_NO);
}

static const Test TESTS[] = {
  {"phone gate: a new phone is not trusted until the board allows it", aNewPhoneIsNotTrustedUntilTheBoardAllowsIt},
  {"phone gate: a refused phone stays refused for a while", aRefusedPhoneStaysRefusedForAWhile},
  {"phone gate: only one phone is the source at a time", onlyOnePhoneIsTheSourceAtATime},
  {"phone gate: a second phone cannot answer or replace the question", aSecondPhoneCannotAnswerOrReplaceTheQuestion},
  {"phone gate: the allowed phone loses its place when it stops posting", theAllowedPhoneLosesItsPlaceWhenItStopsPosting},
  {"phone gate: an unanswered question lapses", anUnansweredQuestionLapses},
  {"phone gate: the clock wrap does not break the rules", theClockWrapDoesNotBreakTheRules},
  {"phone gate: address 0 is never allowed", addressZeroIsNeverAllowed},
};

int main() { return runTests(TESTS); }
