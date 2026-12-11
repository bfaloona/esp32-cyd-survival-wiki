// Host unit tests for firmware/src/th_lookup.h: the English -> Thai lookup that the Thai edition's
// drawing code (l10n.cpp) runs on every text typed in the firmware.
#include <cstring>
#include <string>

#include "host_check.h"
#include "th_lookup.h"

static void findReturnsTheTableEntry() {
  for (int i = 0; i < TH_STR_N; i++) CHECK(thFind(TH_STR[i].en) == TH_STR[i].th);
}

static void findMissesTextThatIsNotInTheTable() {
  CHECK(thFind("") == nullptr);
  CHECK(thFind("This text is not in the table") == nullptr);
  CHECK(thFind("\x01") == nullptr);            // sorts before every entry
  CHECK(thFind("\x7F\x7F") == nullptr);        // sorts after every ASCII entry
  CHECK(thFind("\xFF") == nullptr);
}

static void findNeedsTheWholeText() {
  // A match on part of an entry, or an entry plus more text, is not a match.
  std::string key = TH_STR[TH_STR_N / 2].en;
  CHECK(thFind((key + "x").c_str()) == nullptr);
  if (key.size() > 1) CHECK(thFind(key.substr(0, key.size() - 1).c_str()) != TH_STR[TH_STR_N / 2].th);
}

static void isThaiSpotsAnyNonAsciiByte() {
  CHECK(!thIsThai(""));
  CHECK(!thIsThai("Plain English, 123 ~"));
  CHECK(thIsThai("\xE0\xB8\x81"));
  CHECK(thIsThai("abc \xE0\xB8\x81"));
  CHECK(thIsThai("caf\xC3\xA9"));              // any non-ASCII text is left for the Thai font
}

// An entry that starts with a space, for the count tests: the table holds " arts." style endings.
static const ThStr *spaceEntry() {
  for (int i = 0; i < TH_STR_N; i++) if (TH_STR[i].en[0] == ' ' && TH_STR[i].en[1]) return &TH_STR[i];
  return nullptr;
}

static void countKeepsTheNumberAndTranslatesTheEnd() {
  const ThStr *e = spaceEntry();
  CHECK(e != nullptr);                         // the table has at least one " ..." ending
  if (!e) return;
  for (const char *count : {"6", "12", "1,204", "3.5"}) {
    std::string s = std::string(count) + e->en;
    const char *tail = nullptr;
    const char *p = thCountTail(s.c_str(), tail);
    CHECK(p == s.c_str() + strlen(count));     // the split is at the space after the count
    CHECK(tail == e->th);
  }
}

static void countRuleNeedsACountAndAKnownEnd() {
  const ThStr *e = spaceEntry();
  if (!e) { CHECK(false); return; }
  const char *tail = nullptr;
  std::string ending = e->en;
  CHECK(thCountTail(("six" + ending).c_str(), tail) == nullptr);        // not a number
  CHECK(thCountTail(("6a" + ending).c_str(), tail) == nullptr);
  CHECK(thCountTail("6 of something unknown", tail) == nullptr);        // the end has no entry
  CHECK(thCountTail("6", tail) == nullptr);
  CHECK(thCountTail("", tail) == nullptr);                              // nothing past the terminator is read
  CHECK(thCountTail(" ", tail) == nullptr);
  CHECK(tail == nullptr);
}

static const Test TESTS[] = {
  {"th lookup: every table key finds its Thai", findReturnsTheTableEntry},
  {"th lookup: text outside the table finds nothing", findMissesTextThatIsNotInTheTable},
  {"th lookup: the whole text has to match", findNeedsTheWholeText},
  {"th lookup: any non-ASCII byte counts as Thai", isThaiSpotsAnyNonAsciiByte},
  {"th count: the number stays and the end is translated", countKeepsTheNumberAndTranslatesTheEnd},
  {"th count: needs a count and a known end", countRuleNeedsACountAndAKnownEnd},
};

int main() { return runTests(TESTS); }
