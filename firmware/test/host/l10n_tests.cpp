// Host unit tests for firmware/src/th_lookup.h: the English -> Thai lookup that the Thai edition's
// drawing code (l10n.cpp) runs on every text typed in the firmware.
#include <cstring>
#include <string>

#include "host_check.h"
#include "th_lookup.h"
#include "th_strings.h"

// The firmware's own table, as l10n.cpp passes it
static const char *find(const char *s) { return thFind(TH_STR, TH_STR_N, s); }

// A small table for the count rule, so the tests do not depend on which strings the translators keep
struct Row { const char *en; const char *th; };
static const Row ENDS[] = {{" arts.", "TH-ARTS"}, {" km", "TH-KM"}, {"Back", "TH-BACK"}};
static const int N_ENDS = 3;
static const char *countTail(const char *s, const char *&tail) { return thCountTail(ENDS, N_ENDS, s, tail); }

static void findReturnsTheTableEntry() {
  for (int i = 0; i < TH_STR_N; i++) CHECK(find(TH_STR[i].en) == TH_STR[i].th);
}

static void findMissesTextThatIsNotInTheTable() {
  CHECK(find("") == nullptr);
  CHECK(find("This text is not in the table") == nullptr);
  CHECK(find("\x01") == nullptr);            // sorts before every entry
  CHECK(find("\x7F\x7F") == nullptr);        // sorts after every ASCII entry
  CHECK(find("\xFF") == nullptr);
}

static void findNeedsTheWholeText() {
  // A match on part of an entry, or an entry plus more text, is not a match.
  std::string key = TH_STR[TH_STR_N / 2].en;
  CHECK(find((key + "x").c_str()) == nullptr);
  if (key.size() > 1) CHECK(find(key.substr(0, key.size() - 1).c_str()) != TH_STR[TH_STR_N / 2].th);
}

static void isThaiSpotsAnyNonAsciiByte() {
  CHECK(!thIsThai(""));
  CHECK(!thIsThai("Plain English, 123 ~"));
  CHECK(thIsThai("\xE0\xB8\x81"));
  CHECK(thIsThai("abc \xE0\xB8\x81"));
  CHECK(thIsThai("caf\xC3\xA9"));              // any non-ASCII text is left for the Thai font
}

static void countKeepsTheNumberAndTranslatesTheEnd() {
  for (const char *count : {"6", "12", "1,204", "3.5"}) {
    std::string s = std::string(count) + " arts.";
    const char *tail = nullptr;
    const char *p = countTail(s.c_str(), tail);
    CHECK(p == s.c_str() + strlen(count));     // the split is at the space after the count
    CHECK(tail && !strcmp(tail, "TH-ARTS"));
  }
  const char *tail = nullptr;
  CHECK(countTail("40 km", tail) != nullptr);
  CHECK_STR(tail ? tail : "", "TH-KM");
}

static void countRuleNeedsACountAndAKnownEnd() {
  const char *tail = nullptr;
  CHECK(countTail("six arts.", tail) == nullptr);                 // not a number
  CHECK(countTail("6a arts.", tail) == nullptr);
  CHECK(countTail("6 of something unknown", tail) == nullptr);    // the end has no entry
  CHECK(countTail("6 Back", tail) == nullptr);                    // the entry is "Back", not " Back"
  CHECK(countTail("6", tail) == nullptr);
  CHECK(countTail("", tail) == nullptr);                          // nothing past the terminator is read
  CHECK(countTail(" ", tail) == nullptr);
  CHECK(tail == nullptr);
}

static void firmwareTableHasCountEndings() {
  // l10n.cpp relies on entries such as " arts." for the count rule to have something to find.
  int n = 0;
  for (int i = 0; i < TH_STR_N; i++) if (TH_STR[i].en[0] == ' ' && TH_STR[i].en[1]) n++;
  CHECK(n > 0);
}

static const Test TESTS[] = {
  {"th lookup: every table key finds its Thai", findReturnsTheTableEntry},
  {"th lookup: text outside the table finds nothing", findMissesTextThatIsNotInTheTable},
  {"th lookup: the whole text has to match", findNeedsTheWholeText},
  {"th lookup: any non-ASCII byte counts as Thai", isThaiSpotsAnyNonAsciiByte},
  {"th count: the number stays and the end is translated", countKeepsTheNumberAndTranslatesTheEnd},
  {"th count: needs a count and a known end", countRuleNeedsACountAndAKnownEnd},
  {"th count: the firmware table has endings for it", firmwareTableHasCountEndings},
};

int main() { return runTests(TESTS); }
