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
  g.answer(g.asker, true, 6000);
  CHECK(g.asking(6000) == 0);
  CHECK(g.post(ANN, 7000) == PHONE_OK);
}

static void aRefusedPhoneStaysRefusedForAWhile() {
  PhoneGate g;
  CHECK(g.post(ANN, 1000) == PHONE_ASK);
  g.answer(g.asker, false, 2000);
  CHECK(g.post(ANN, 3000) == PHONE_NO);
  CHECK(g.asking(3000) == 0);                          // and the board is not asked again
  CHECK(g.post(ANN, 2000 + PHONE_REFUSE_MS - 1) == PHONE_NO);
  CHECK(g.post(ANN, 2000 + PHONE_REFUSE_MS + 1) == PHONE_ASK);
}

static void onlyOnePhoneIsTheSourceAtATime() {
  PhoneGate g;
  g.post(ANN, 1000);
  g.answer(g.asker, true, 2000);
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
  g.answer(g.asker, true, 3000);
  CHECK(g.post(BOB, 4000) == PHONE_NO);
  CHECK(g.post(ANN, 4000) == PHONE_OK);
}

static void theAllowedPhoneLosesItsPlaceWhenItStopsPosting() {
  PhoneGate g;
  g.post(ANN, 1000);
  g.answer(g.asker, true, 2000);
  CHECK(g.post(ANN, 2000 + PHONE_KEEP_MS) == PHONE_OK);              // each post renews it
  CHECK(g.post(ANN, 2000 + 2 * PHONE_KEEP_MS) == PHONE_OK);
  uint32_t later = 2000 + 3 * PHONE_KEEP_MS + 1;
  CHECK(g.post(BOB, later) == PHONE_ASK);                            // ANN went quiet: BOB may ask
  CHECK(g.post(ANN, later) == PHONE_NO);
}

static void theQuestionStaysWhileThePhoneKeepsPosting() {
  // The board may be asleep, and a sleeping board shows no question: the phone must not lose its turn for that.
  PhoneGate g;
  uint32_t t = 1000;
  for (int i = 0; i < 20; i++, t += 15000) CHECK(g.post(ANN, t) == PHONE_ASK);
  CHECK(g.asking(t) == ANN);
  g.answer(g.asker, true, t);
  CHECK(g.post(ANN, t + 1) == PHONE_OK);
}

static void theQuestionGoesAwayWhenThePhoneStopsPosting() {
  PhoneGate g;
  CHECK(g.post(ANN, 1000) == PHONE_ASK);
  CHECK(g.asking(1000 + PHONE_ASK_MS - 1) == ANN);
  CHECK(g.asking(1000 + PHONE_ASK_MS + 1) == 0);
  g.answer(ANN, true, 1000 + PHONE_ASK_MS + 2);             // a late tap allows nothing
  CHECK(g.post(ANN, 1000 + PHONE_ASK_MS + 3) == PHONE_ASK);          // the phone has to ask again
}

static void severalRefusedPhonesAllStayRefused() {
  // One refusal slot would let two phones take turns to bring the question back.
  PhoneGate g;
  uint32_t t = 1000;
  for (uint32_t a = 1; a <= PHONE_REFUSED_MAX; a++, t += 1000) {
    CHECK(g.post(a, t) == PHONE_ASK);
    g.answer(g.asker, false, t);
  }
  for (uint32_t a = 1; a <= PHONE_REFUSED_MAX; a++) CHECK(g.post(a, t) == PHONE_NO);
  CHECK(g.asking(t) == 0);
  CHECK(g.post(ANN, t) == PHONE_ASK);                  // one more refusal than there are slots:
  g.answer(g.asker, false, t);
  CHECK(g.post(ANN, t + 1) == PHONE_NO);               // the new one is kept,
  CHECK(g.post(1, t + 2) == PHONE_ASK);                // and the oldest is forgotten
}

static void anAnswerCountsOnlyForThePhoneTheScreenShowed() {
  // The first phone goes away and a second takes the question just before the user taps Allow.
  PhoneGate g;
  CHECK(g.post(ANN, 1000) == PHONE_ASK);
  uint32_t t = 1000 + PHONE_ASK_MS + 1;
  CHECK(g.post(BOB, t) == PHONE_ASK);
  g.answer(ANN, true, t + 1);                          // the screen still showed ANN
  CHECK(g.post(BOB, t + 2) == PHONE_ASK);              // BOB is not allowed by that tap
  CHECK(g.post(ANN, t + 2) == PHONE_NO);
}

static void resetForgetsEveryPhone() {
  PhoneGate g;
  g.post(ANN, 1000);
  g.answer(g.asker, true, 2000);
  CHECK(g.post(ANN, 3000) == PHONE_OK);
  g.reset();
  CHECK(g.post(ANN, 4000) == PHONE_ASK);               // the allowed phone has to ask again
}

static void theClockWrapDoesNotBreakTheRules() {
  PhoneGate g;
  uint32_t t = 0xFFFFFF00u;                            // just before millis() wraps to 0
  g.post(ANN, t);
  g.answer(g.asker, true, t + 10);
  CHECK(g.post(ANN, t + 0x200) == PHONE_OK);           // after the wrap
  CHECK(g.post(BOB, t + 0x300) == PHONE_NO);
}

static void addressZeroIsNeverAllowed() {
  PhoneGate g;
  CHECK(g.post(0, 1000) == PHONE_NO);                  // 0 means "no phone" inside the gate
  g.answer(g.asker, true, 2000);
  CHECK(g.post(0, 3000) == PHONE_NO);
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
  {"phone gate: reset forgets every phone", resetForgetsEveryPhone},
  {"phone gate: the clock wrap does not break the rules", theClockWrapDoesNotBreakTheRules},
  {"phone gate: address 0 is never allowed", addressZeroIsNeverAllowed},
};

int main() { return runTests(TESTS); }
