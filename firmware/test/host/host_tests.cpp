/*
Host unit tests for firmware/src/utf8.h and firmware/src/th_strings.h.
They run on a desktop compiler, with no ESP32 toolchain and no board.

Build and run from the repo root:
  g++ -std=c++17 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all \
      -I firmware/src firmware/test/host/host_tests.cpp -o host_tests
  ./host_tests

The sanitizers are part of the tests: a read past a buffer only fails the run when they are on.
*/

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "utf8.h"
#include "th_strings.h"

static int checksFailed = 0;

#define CHECK(cond) \
  do { \
    if (!(cond)) { \
      if (checksFailed < 20) printf("\n    line %d: CHECK(%s)", __LINE__, #cond); \
      checksFailed++; \
    } \
  } while (0)

// Thai letters as UTF-8. Adjacent literals join after the escapes are read, so "\xE0\xB8\x81" "a" is safe.
#define KO_KAI    "\xE0\xB8\x81"  // U+0E01 consonant
#define KHO_KHAI  "\xE0\xB8\x82"  // U+0E02 consonant
#define PAIYANNOI "\xE0\xB8\xAF"  // U+0E2F sign, the first code point after the consonants
#define SARA_A    "\xE0\xB8\xB0"  // U+0E30 vowel that takes its own cell
#define MAI_HAN   "\xE0\xB8\xB1"  // U+0E31 mark above
#define SARA_AA   "\xE0\xB8\xB2"  // U+0E32 vowel that takes its own cell
#define SARA_AM   "\xE0\xB8\xB3"  // U+0E33
#define SARA_I    "\xE0\xB8\xB4"  // U+0E34 mark above
#define SARA_E    "\xE0\xB9\x80"  // U+0E40 leading vowel
#define MAI_EK    "\xE0\xB9\x88"  // U+0E48 tone mark
#define ZWSP      "\xE2\x80\x8B"  // U+200B zero width space (a line break point in the Thai text)
#define ZWJ       "\xE2\x80\x8D"  // U+200D zero width joiner

// A heap copy with no spare byte and no terminator: AddressSanitizer reports any read past n.
static char *exact(const char *bytes, int n) {
  char *b = (char *)malloc(n);
  if (n && !b) abort();
  if (n) memcpy(b, bytes, n);
  return b;
}

struct Decoded { uint32_t cp; int pos; };

static Decoded decodeFirst(const char *bytes, int n) {
  char *b = exact(bytes, n);
  int p = 0;
  uint32_t cp = utf8Decode(b, n, p);
  free(b);
  return {cp, p};
}

static int clusterEnd(const char *bytes, int n, int start) {
  char *b = exact(bytes, n);
  int e = utf8ClusterEnd(b, n, start);
  free(b);
  return e;
}

// ---------- utf8Decode ----------

static void decodeValidSequences() {
  struct { const char *bytes; int n; uint32_t cp; } cases[] = {
    {"A", 1, 0x41},
    {"\x7F", 1, 0x7F},
    {"\xC2\x80", 2, 0x80},                // the first and last code point of each length
    {"\xC3\xA9", 2, 0xE9},
    {"\xDF\xBF", 2, 0x7FF},
    {"\xE0\xA0\x80", 3, 0x800},
    {KO_KAI, 3, 0x0E01},
    {"\xED\x9F\xBF", 3, 0xD7FF},          // the code points on each side of the surrogates
    {"\xEE\x80\x80", 3, 0xE000},
    {"\xEF\xBF\xBF", 3, 0xFFFF},
    {"\xF0\x90\x80\x80", 4, 0x10000},
    {"\xF0\x9F\x98\x80", 4, 0x1F600},
    {"\xF4\x8F\xBF\xBF", 4, 0x10FFFF},
  };
  for (auto &c : cases) {
    Decoded d = decodeFirst(c.bytes, c.n);
    CHECK(d.cp == c.cp);
    CHECK(d.pos == c.n);
  }
}

static void decodeRejectsMalformed() {
  struct { const char *bytes; int n; } cases[] = {
    {"\x80", 1}, {"\xBF", 1},                         // a continuation byte with no lead byte
    {"\xC0\x80", 2}, {"\xC1\xBF", 2},                 // overlong 2 byte forms
    {"\xE0\x80\x80", 3}, {"\xE0\x9F\xBF", 3},         // overlong 3 byte forms
    {"\xF0\x80\x80\x80", 4}, {"\xF0\x8F\xBF\xBF", 4}, // overlong 4 byte forms
    {"\xED\xA0\x80", 3}, {"\xED\xBF\xBF", 3},         // surrogates
    {"\xF4\x90\x80\x80", 4},                          // above U+10FFFF
    {"\xF5\x80\x80\x80", 4}, {"\xFF", 1},             // bytes that are never valid
    {"\xC3" "A", 2},                                  // a bad continuation byte
    {"\xE0\xB8" "A", 3},
    {"\xF0\x9F\x98" "A", 4},
  };
  for (auto &c : cases) {
    Decoded d = decodeFirst(c.bytes, c.n);
    CHECK(d.cp == 0xFFFD);
    CHECK(d.pos > 0 && d.pos <= c.n);
  }
}

// A broken sequence must not swallow the valid character that follows it.
static void decodeResumesAfterBadSequence() {
  struct { const char *bytes; int n; } cases[] = {
    {"\xC3" "A", 2}, {"\xE0\xB8" "A", 3}, {"\xF0\x9F\x98" "A", 4}, {"\x80" "A", 2},
  };
  for (auto &c : cases) {
    char *b = exact(c.bytes, c.n);
    int p = 0;
    bool sawA = false;
    while (p < c.n) if (utf8Decode(b, c.n, p) == 'A') sawA = true;
    CHECK(sawA);
    CHECK(p == c.n);
    free(b);
  }
}

static void decodeStopsAtBufferEnd() {
  const char *whole[] = {"\xC3\xA9", KO_KAI, "\xF0\x9F\x98\x80"};
  for (const char *w : whole) {
    int full = (int)strlen(w);
    for (int n = 1; n < full; n++) {                  // every sequence that the buffer end cuts off
      Decoded d = decodeFirst(w, n);
      CHECK(d.cp == 0xFFFD);
      CHECK(d.pos > 0 && d.pos <= n);
    }
  }
  char *b = exact("A", 1);
  int p = 1;
  CHECK(utf8Decode(b, 1, p) == 0);                    // at the end: no character, no move
  CHECK(p == 1);
  free(b);
  b = exact("", 0);
  p = 0;
  CHECK(utf8Decode(b, 0, p) == 0);
  CHECK(p == 0);
  free(b);
}

// Every buffer of 1, 2 and 3 bytes: each call moves forward, stays inside the buffer and returns a real code point.
static void decodeAllShortBuffers() {
  for (int n = 1; n <= 3; n++) {
    unsigned char *b = (unsigned char *)malloc(n);
    if (!b) abort();
    uint32_t total = 1u << (8 * n);
    bool ok = true;
    for (uint32_t v = 0; v < total && ok; v++) {
      for (int i = 0; i < n; i++) b[i] = (unsigned char)(v >> (8 * i));
      int p = 0;
      while (p < n) {
        int before = p;
        uint32_t cp = utf8Decode((const char *)b, n, p);
        if (p <= before || p > n || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) { ok = false; break; }
      }
    }
    CHECK(ok);
    free(b);
  }
}

// ---------- utf8ClusterEnd ----------

static void clusterKeepsMarksWithConsonant() {
  const char *s = KO_KAI SARA_I MAI_EK KHO_KHAI;      // consonant, vowel mark, tone mark, consonant
  CHECK(clusterEnd(s, 12, 0) == 9);
  CHECK(clusterEnd(s, 12, 9) == 12);
  CHECK(clusterEnd(KO_KAI MAI_HAN KHO_KHAI, 9, 0) == 6);
  CHECK(clusterEnd("ab", 2, 0) == 1);
  CHECK(clusterEnd(KO_KAI SARA_A, 6, 0) == 3);        // these three take their own cell and start a new cluster
  CHECK(clusterEnd(KO_KAI SARA_AA, 6, 0) == 3);
  CHECK(clusterEnd(KO_KAI ZWSP, 6, 0) == 3);
}

static void clusterKeepsLeadingVowelWithConsonant() {
  const char *s = SARA_E KO_KAI MAI_EK KHO_KHAI;      // leading vowel, consonant, tone mark, consonant
  CHECK(clusterEnd(s, 12, 0) == 9);
  CHECK(clusterEnd(s, 12, 9) == 12);
  CHECK(clusterEnd(SARA_E "a", 4, 0) == 3);           // no Thai consonant follows: the vowel stands alone
  CHECK(clusterEnd(SARA_E SARA_E, 6, 0) == 3);
  CHECK(clusterEnd(SARA_E PAIYANNOI, 6, 0) == 3);
  CHECK(clusterEnd(SARA_E, 3, 0) == 3);               // a leading vowel as the last character
}

static void clusterKeepsSaraAmAndJoiner() {
  CHECK(clusterEnd(KO_KAI SARA_AM KHO_KHAI, 9, 0) == 6);
  CHECK(clusterEnd(KO_KAI MAI_EK SARA_AM, 9, 0) == 9);
  CHECK(clusterEnd(KO_KAI ZWJ KHO_KHAI, 9, 0) == 6);
}

static void clusterStopsAtBufferEnd() {
  CHECK(clusterEnd(KO_KAI "\xE0\xB8", 5, 0) == 3);    // a mark cut off by the buffer end is not part of the cluster
  CHECK(clusterEnd(SARA_E "\xE0\xB8", 5, 0) == 3);
  int e = clusterEnd(KO_KAI "\xE0\xB8", 5, 3);
  CHECK(e > 3 && e <= 5);
  CHECK(clusterEnd(KO_KAI, 3, 3) == 3);               // start at the end: nothing to read
}

// ---------- utf8PreviousCluster ----------

static void previousClusterFindsLastStart() {
  struct { const char *s; int want; } cases[] = {
    {"", 0},
    {"a", 0},
    {"ab", 1},
    {KO_KAI KHO_KHAI, 3},
    {"ab" KO_KAI SARA_I MAI_EK, 2},
    {"x" SARA_E KO_KAI, 1},
    {KO_KAI SARA_AA, 3},
  };
  for (auto &c : cases) {
    int n = (int)strlen(c.s);
    char *b = exact(c.s, n);
    CHECK(utf8PreviousCluster(b, n) == c.want);
    free(b);
  }
}

// ---------- utf8Copy ----------

// Clusters: a | b | KO_KAI SARA_I MAI_EK | c | SARA_E KHO_KHAI | d
static const char COPY_SRC[] = "ab" KO_KAI SARA_I MAI_EK "c" SARA_E KHO_KHAI "d";
static const int COPY_LEN = 19;
static const int COPY_BOUNDS[] = {0, 1, 2, 11, 12, 18, 19};

static void copyWithNoRoomWritesNothing() {
  char *dst = (char *)malloc(1);
  if (!dst) abort();
  dst[0] = 'Z';
  CHECK(utf8Copy(dst, "abc", 0) == 0);
  CHECK(dst[0] == 'Z');
  free(dst);
}

static void copyStaysInsideCapacity() {
  CHECK((int)strlen(COPY_SRC) == COPY_LEN);
  for (int cap = 1; cap <= COPY_LEN + 2; cap++) {
    char *dst = (char *)malloc(cap);                  // exactly cap bytes: a write past it fails the run
    if (!dst) abort();
    memset(dst, 0x7F, cap);
    size_t n = utf8Copy(dst, COPY_SRC, cap);
    CHECK(n < (size_t)cap);
    if (n < (size_t)cap) {
      CHECK(dst[n] == 0);
      CHECK(memcmp(dst, COPY_SRC, n) == 0);
    }
    free(dst);
  }
}

static void copyNeverSplitsCluster() {
  for (int cap = 1; cap <= COPY_LEN + 2; cap++) {
    int want = 0;                                     // the last cluster boundary that leaves room for the zero byte
    for (int b : COPY_BOUNDS) if (b < cap) want = b;
    char *dst = (char *)malloc(cap);
    if (!dst) abort();
    CHECK((int)utf8Copy(dst, COPY_SRC, cap) == want);
    free(dst);
  }
  char small[3];
  CHECK(utf8Copy(small, "hello", sizeof(small)) == 2);
  CHECK(strcmp(small, "he") == 0);
}

// ---------- th_strings.h ----------
// findStr in l10n.cpp is a binary search with strcmp. These tests check what that search needs from the table.

static const int TH_ROWS = (int)(sizeof(TH_STR) / sizeof(TH_STR[0]));

static bool tableHasNoHoles() {
  for (int i = 0; i < TH_ROWS; i++) if (!TH_STR[i].en || !TH_STR[i].th) return false;
  return true;
}

static void tableCountMatchesArray() {
  CHECK(TH_STR_N == TH_ROWS);
  CHECK(TH_STR_N > 0);
}

static void tableHasNoEmptyText() {
  CHECK(tableHasNoHoles());
  if (!tableHasNoHoles()) return;
  for (int i = 0; i < TH_ROWS; i++) {
    CHECK(TH_STR[i].en[0] != 0);
    CHECK(TH_STR[i].th[0] != 0);
  }
}

// Strictly ascending also means no key appears twice.
static void tableKeysAscend() {
  if (!tableHasNoHoles()) { CHECK(false); return; }
  for (int i = 1; i < TH_ROWS; i++) CHECK(strcmp(TH_STR[i - 1].en, TH_STR[i].en) < 0);
}

static void tableSearchFindsEveryKey() {
  if (!tableHasNoHoles() || TH_STR_N != TH_ROWS) { CHECK(false); return; }  // a wrong count would send the search past the array
  for (int i = 0; i < TH_ROWS; i++) {
    int lo = 0, hi = TH_STR_N - 1, found = -1;
    while (lo <= hi) {
      int m = (lo + hi) / 2;
      int c = strcmp(TH_STR[m].en, TH_STR[i].en);
      if (c == 0) { found = m; break; }
      if (c < 0) lo = m + 1; else hi = m - 1;
    }
    CHECK(found == i);
  }
}

static bool validUtf8(const char *s) {
  int n = (int)strlen(s), p = 0;
  while (p < n) if (utf8Decode(s, n, p) == 0xFFFD) return false;
  return true;
}

static void tableTextIsValidUtf8() {
  if (!tableHasNoHoles()) { CHECK(false); return; }
  for (int i = 0; i < TH_ROWS; i++) {
    CHECK(validUtf8(TH_STR[i].en));
    CHECK(validUtf8(TH_STR[i].th));
  }
}

// ---------- runner ----------

struct Test { const char *name; void (*run)(); };

static const Test TESTS[] = {
  {"utf8Decode: valid 1 to 4 byte sequences", decodeValidSequences},
  {"utf8Decode: malformed input gives U+FFFD", decodeRejectsMalformed},
  {"utf8Decode: resumes after a bad sequence", decodeResumesAfterBadSequence},
  {"utf8Decode: stops at the buffer end", decodeStopsAtBufferEnd},
  {"utf8Decode: every 1, 2 and 3 byte buffer", decodeAllShortBuffers},
  {"utf8ClusterEnd: marks stay with the consonant", clusterKeepsMarksWithConsonant},
  {"utf8ClusterEnd: leading vowel stays with the consonant", clusterKeepsLeadingVowelWithConsonant},
  {"utf8ClusterEnd: sara am and the joiner stay in the cluster", clusterKeepsSaraAmAndJoiner},
  {"utf8ClusterEnd: stops at the buffer end", clusterStopsAtBufferEnd},
  {"utf8PreviousCluster: start of the last cluster", previousClusterFindsLastStart},
  {"utf8Copy: capacity 0 writes nothing", copyWithNoRoomWritesNothing},
  {"utf8Copy: stays inside the capacity and ends with 0", copyStaysInsideCapacity},
  {"utf8Copy: never splits a Thai cluster", copyNeverSplitsCluster},
  {"th_strings: TH_STR_N matches the array", tableCountMatchesArray},
  {"th_strings: no empty key or value", tableHasNoEmptyText},
  {"th_strings: keys strictly ascending", tableKeysAscend},
  {"th_strings: binary search finds every key", tableSearchFindsEveryKey},
  {"th_strings: all text is valid UTF-8", tableTextIsValidUtf8},
};

int main() {
  // Unbuffered, and the name first: when a sanitizer stops the run, the log still shows which test was running.
  setvbuf(stdout, nullptr, _IONBF, 0);
  int failed = 0, count = (int)(sizeof(TESTS) / sizeof(TESTS[0]));
  for (const Test &t : TESTS) {
    checksFailed = 0;
    printf("%s ... ", t.name);
    t.run();
    printf("%s\n", checksFailed ? "\n  FAIL" : "PASS");
    if (checksFailed) failed++;
  }
  printf("%d tests, %d failed\n", count, failed);
  return failed ? 1 : 0;
}
