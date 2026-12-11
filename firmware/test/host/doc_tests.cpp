// Host unit tests for firmware/src/doctext.h: the text clean-up and line wrapping behind the article
// renderer (doc.cpp). A fixed-width "font" stands in for the display.
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "host_check.h"
#include "doctext.h"

#define KO_KAI   "\xE0\xB8\x81"  // U+0E01 Thai consonant
#define MAI_EK   "\xE0\xB9\x88"  // U+0E48 Thai tone mark
#define SARA_E   "\xE0\xB9\x80"  // U+0E40 Thai leading vowel
#define ZWSP     "\xE2\x80\x8B"  // U+200B zero width space

// Runs a clean-up function on a heap copy with exactly len + 1 bytes, so AddressSanitizer reports any
// write past the room the firmware gives it.
static std::string cleaned(void (*fn)(char *, int &), const std::string &in) {
  int len = (int)in.size();
  char *b = (char *)malloc(len + 1);
  if (!b) abort();
  memcpy(b, in.data(), len);
  b[len] = 0;
  fn(b, len);
  std::string out(b, len);
  if (b[len] != 0) out += "<no terminator>";
  free(b);
  return out;
}

static void asciiKeepsPlainTextAndDropsCr() {
  CHECK(cleaned(docSanitizeAscii, "Boil water\r\nfor 1 minute.\r\n") == "Boil water\nfor 1 minute.\n");
  CHECK(cleaned(docSanitizeAscii, "") == "");
}

static void asciiMapsCommonPunctuation() {
  CHECK(cleaned(docSanitizeAscii, "\xE2\x80\x98it\xE2\x80\x99s\xE2\x80\x99") == "'it's'");
  CHECK(cleaned(docSanitizeAscii, "\xE2\x80\x9Cquote\xE2\x80\x9D") == "\"quote\"");
  CHECK(cleaned(docSanitizeAscii, "a\xE2\x80\x93" "b\xE2\x80\x94" "c") == "a-b-c");
  CHECK(cleaned(docSanitizeAscii, "\xE2\x80\xA2 item") == "* item");
  CHECK(cleaned(docSanitizeAscii, "wait\xE2\x80\xA6") == "wait...");
  CHECK(cleaned(docSanitizeAscii, "212\xC2\xB0" "F") == "212F");
  CHECK(cleaned(docSanitizeAscii, "5 \xC2\xB5m") == "5 um");
  CHECK(cleaned(docSanitizeAscii, "2 \xC3\x97 4") == "2 x 4");
  CHECK(cleaned(docSanitizeAscii, "a\xC2\xA0" "b") == "a b");
  CHECK(cleaned(docSanitizeAscii, "A \xE2\x86\x92 B") == "A -> B");
  CHECK(cleaned(docSanitizeAscii, "\xE2\x89\x88" "5, \xE2\x89\xA5" "6, \xE2\x89\xA4" "7") == "~5, >=6, <=7");
}

static void asciiReplacesUnknownCharacters() {
  CHECK(cleaned(docSanitizeAscii, "caf\xC3\xA9") == "caf?");                    // 2 bytes
  CHECK(cleaned(docSanitizeAscii, KO_KAI "x") == "?x");                         // 3 bytes
  CHECK(cleaned(docSanitizeAscii, "\xF0\x9F\x94\xA5 fire") == "? fire");        // 4 bytes
  CHECK(cleaned(docSanitizeAscii, "\xE2\x80\x8B") == "?");                      // a general punctuation mark with no rule
  CHECK(cleaned(docSanitizeAscii, "a\x80z") == "a?z");                          // a stray continuation byte
}

static void asciiHandlesTextCutMidCharacter() {
  // A file cut at the size limit can end in the middle of a character. Nothing past the end may be read.
  CHECK(cleaned(docSanitizeAscii, "ok\xC3") == "ok?");
  CHECK(cleaned(docSanitizeAscii, "ok\xE2") == "ok?");
  CHECK(cleaned(docSanitizeAscii, "ok\xE2\x80") == "ok?");
  CHECK(cleaned(docSanitizeAscii, "ok\xF0\x9F") == "ok?");
}

static void asciiNeverGrowsTheText() {
  // The clean-up works in place, so no rule may write more bytes than it reads.
  const char *cases[] = {"\xE2\x80\xA6", "\xE2\x86\x92", "\xE2\x89\xA5", "\xE2\x89\xA4", "\xE2\x80\xA6\xE2\x80\xA6\xE2\x86\x92"};
  for (const char *c : cases) CHECK(cleaned(docSanitizeAscii, c).size() <= strlen(c));
}

static void thaiKeepsUtf8AndDropsBomAndCr() {
  CHECK(cleaned(docSanitizeThai, "\xEF\xBB\xBF" KO_KAI MAI_EK "\r\n" "abc\xE2\x80\x99") == KO_KAI MAI_EK "\n" "abc\xE2\x80\x99");
  CHECK(cleaned(docSanitizeThai, KO_KAI "\xEF\xBB\xBF") == KO_KAI "\xEF\xBB\xBF");   // only a BOM at the start goes
  CHECK(cleaned(docSanitizeThai, "\xEF\xBB") == "\xEF\xBB");
  CHECK(cleaned(docSanitizeThai, "") == "");
}

static void sanitizeFollowsTheBuild() {
#ifdef LANG_TH
  CHECK(cleaned(docSanitize, KO_KAI) == KO_KAI);
#else
  CHECK(cleaned(docSanitize, KO_KAI) == "?");
#endif
}

static void stripRemovesInlineMarkdown() {
  CHECK(cleaned(docStripInline, "**Stop** the __bleeding__ with `pressure`.") == "Stop the bleeding with pressure.");
  CHECK(cleaned(docStripInline, "See [CPR](cpr.md) now.") == "See CPR now.");
  CHECK(cleaned(docStripInline, "[a](b)[c](d)") == "ac");
  CHECK(cleaned(docStripInline, "2 * 3 and snake_case") == "2 * 3 and snake_case");   // single marks stay
}

static void stripLeavesImagesAndBrokenLinks() {
  CHECK(cleaned(docStripInline, "![A fire](img/fire.jpg)") == "![A fire](img/fire.jpg)");
  CHECK(cleaned(docStripInline, "[no link] here") == "[no link] here");
  CHECK(cleaned(docStripInline, "[open](never closed") == "[open](never closed");
  CHECK(cleaned(docStripInline, "[text]\n(url)") == "[text]\n(url)");
  CHECK(cleaned(docStripInline, "[text](split\nurl)") == "[text](split\nurl)");
  CHECK(cleaned(docStripInline, "end [") == "end [");
  CHECK(cleaned(docStripInline, "end [x]") == "end [x]");
  CHECK(cleaned(docStripInline, "end *") == "end *");
}

static void sliceCutsToTheBuffer() {
  char tmp[8];
  CHECK(!strcmp(docSlice(tmp, sizeof(tmp), "hello world", 6, 5, false), "world"));
  CHECK(!strcmp(docSlice(tmp, sizeof(tmp), "hello world", 0, 11, false), "hello w"));
  CHECK(!strcmp(docSlice(tmp, sizeof(tmp), "hello", 2, 0, false), ""));
  // "ab" + two Thai letters is 8 bytes: with 7 bytes of room the second letter is left out whole
  CHECK(!strcmp(docSlice(tmp, sizeof(tmp), "ab" KO_KAI KO_KAI, 0, 8, true), "ab" KO_KAI));
  CHECK(strlen(docSlice(tmp, sizeof(tmp), "ab" KO_KAI KO_KAI, 0, 8, false)) == 7);
}

// ---------- wrapping ----------

struct Line { std::string text; };

// Every byte is 10 pixels wide, except that Thai marks and the zero width space take no room.
struct FixedFont {
  const char *buf;
  int calls = 0;
  int operator()(int start, int n) {
    calls++;
    int w = 0, p = start;
    while (p < start + n) {
      uint32_t cp = utf8Decode(buf, start + n, p);
      if (!thaiMark(cp) && cp != 0x200B) w += 10;
    }
    return w;
  }
};

template <class Next>
static std::vector<std::string> wrapAll(Next next, const std::string &text, int width) {
  std::vector<std::string> lines;
  int end = (int)text.size(), pos = 0, a = 0, b = 0;
  char *heap = (char *)malloc(end ? end : 1);   // no spare byte: a read past `end` is reported
  if (!heap) abort();
  memcpy(heap, text.data(), end);
  FixedFont font{heap};
  while (next(heap, pos, end, width, font, a, b)) {
    if (b <= a || b > end || lines.size() > 1000) { lines.push_back("<no progress>"); break; }
    lines.push_back(std::string(heap + a, b - a));
    pos = b;
  }
  free(heap);
  return lines;
}

static std::vector<std::string> wrapAscii(const std::string &t, int w) {
  return wrapAll([](const char *b, int p, int e, int wd, FixedFont &f, int &a, int &z) { return docNextLineAscii(b, p, e, wd, f, a, z); }, t, w);
}
static std::vector<std::string> wrapThai(const std::string &t, int w) {
  return wrapAll([](const char *b, int p, int e, int wd, FixedFont &f, int &a, int &z) { return docNextLineThai(b, p, e, wd, f, a, z); }, t, w);
}

static void asciiWrapBreaksAtSpaces() {
  auto l = wrapAscii("Boil the water for one minute", 100);   // 10 characters a line
  CHECK(l.size() == 3);
  if (l.size() == 3) {
    CHECK(l[0] == "Boil the");
    CHECK(l[1] == "water for");
    CHECK(l[2] == "one minute");                // exactly as wide as the line: it fits
  }
}

static void asciiWrapSkipsExtraSpaces() {
  auto l = wrapAscii("   one   two   ", 100);
  CHECK(l.size() == 1);
  if (l.size() == 1) CHECK(l[0] == "one   two");
  CHECK(wrapAscii("", 100).empty());
  CHECK(wrapAscii("     ", 100).empty());
}

static void asciiWrapCutsAWordThatIsTooLong() {
  auto l = wrapAscii("a supercalifragilistic word", 100);
  CHECK(l.size() == 4);
  if (l.size() == 4) {
    CHECK(l[0] == "a");
    CHECK(l[1] == "supercalif");
    CHECK(l[2] == "ragilistic");
    CHECK(l[3] == "word");
  }
}

static void asciiWrapAlwaysMovesForward() {
  // Narrower than one character: each line still takes one, so the loop ends.
  auto l = wrapAscii("abc", 5);
  CHECK(l.size() == 3);
  CHECK(wrapAscii("abc", 0).size() == 3);
}

static void thaiWrapBreaksBetweenClusters() {
  // Six consonants, each with a tone mark, and no break point: 4 clusters fit in 40 pixels.
  std::string six;
  for (int i = 0; i < 6; i++) six += KO_KAI MAI_EK;
  auto l = wrapThai(six, 40);
  CHECK(l.size() == 2);
  if (l.size() == 2) {
    CHECK(l[0].size() == 4 * 6);             // a mark is never split from its letter
    CHECK(l[1].size() == 2 * 6);
  }
}

static void thaiWrapPrefersWordBreaks() {
  // Words of 3 letters with a zero width space between them. 5 letters fit, so the break goes back to the space.
  std::string word = KO_KAI KO_KAI KO_KAI;
  auto l = wrapThai(word + ZWSP + word + ZWSP + word, 50);
  CHECK(l.size() == 3);
  if (l.size() == 3) {
    CHECK(l[0] == word + ZWSP);
    CHECK(l[1] == word + ZWSP);
    CHECK(l[2] == word);
  }
  auto h = wrapThai("abc-def ghi", 50);       // a hyphen and a space are break points too
  CHECK(h.size() == 3);
  if (h.size() == 3) {
    CHECK(h[0] == "abc-");
    CHECK(h[1] == "def ");
    CHECK(h[2] == "ghi");
  }
}

static void thaiWrapKeepsLeadingVowelWithItsConsonant() {
  std::string text = KO_KAI KO_KAI SARA_E KO_KAI;   // the vowel is written before the consonant it belongs to
  auto l = wrapThai(text, 30);
  CHECK(l.size() == 2);
  if (l.size() == 2) {
    CHECK(l[0] == KO_KAI KO_KAI);
    CHECK(l[1] == SARA_E KO_KAI);
  }
}

static void thaiWrapAlwaysMovesForwardAndStaysInside() {
  CHECK(wrapThai(KO_KAI MAI_EK KO_KAI, 0).size() == 2);
  CHECK(wrapThai("", 100).empty());
  CHECK(wrapThai("   ", 100).empty());
  // Text cut in the middle of a character: no read past the end, and the loop still ends.
  std::string cut = std::string(KO_KAI KO_KAI).substr(0, 5);
  auto l = wrapThai(cut, 100);
  CHECK(!l.empty() && l.back() != "<no progress>");
}

static void thaiWrapLimitsTheMeasuredLine() {
  // One line may not be measured past DOC_THAI_LINE_BYTES, however wide the screen is.
  std::string longRun(2000, 'a');
  auto l = wrapThai(longRun, 1000000);
  CHECK(l.size() == 3);
  if (!l.empty()) CHECK((int)l[0].size() == DOC_THAI_LINE_BYTES);
}

static void nextLineFollowsTheBuild() {
  auto l = wrapAll([](const char *b, int p, int e, int wd, FixedFont &f, int &a, int &z) { return docNextLine(b, p, e, wd, f, a, z); }, "abc-def ghi", 50);
  CHECK(!l.empty());
  if (l.empty()) return;
#ifdef LANG_TH
  CHECK(l[0] == "abc-");                     // the Thai build may break after a hyphen
#else
  CHECK(l[0] == "abc-d");                    // the English build only breaks at spaces, so the long word is cut
#endif
}

static void lineHeights() {
  CHECK(docLineHeight(S_H1, true) == 28 && docLineHeight(S_H1, false) == 34);
  CHECK(docLineHeight(S_H2, true) == 24 && docLineHeight(S_H2, false) == 28);
  CHECK(docLineHeight(S_CAPTION, true) == 16 && docLineHeight(S_CAPTION, false) == 18);
  CHECK(docLineHeight(S_BODY, true) == 20 && docLineHeight(S_BODY, false) == 22);
  CHECK(docLineHeight(S_BULLET, true) == 20 && docLineHeight(S_WARN, false) == 22);
}

static const Test TESTS[] = {
  {"doc sanitize: plain text stays, CR goes", asciiKeepsPlainTextAndDropsCr},
  {"doc sanitize: common punctuation becomes ASCII", asciiMapsCommonPunctuation},
  {"doc sanitize: unknown characters become '?'", asciiReplacesUnknownCharacters},
  {"doc sanitize: text cut mid-character", asciiHandlesTextCutMidCharacter},
  {"doc sanitize: output never longer than input", asciiNeverGrowsTheText},
  {"doc sanitize (Thai): UTF-8 stays, BOM and CR go", thaiKeepsUtf8AndDropsBomAndCr},
  {"doc sanitize: follows the build language", sanitizeFollowsTheBuild},
  {"doc strip: bold, code and links", stripRemovesInlineMarkdown},
  {"doc strip: images and broken links stay", stripLeavesImagesAndBrokenLinks},
  {"doc slice: cut to the buffer, never mid-character", sliceCutsToTheBuffer},
  {"doc wrap: breaks at spaces", asciiWrapBreaksAtSpaces},
  {"doc wrap: extra spaces", asciiWrapSkipsExtraSpaces},
  {"doc wrap: a word wider than the line is cut", asciiWrapCutsAWordThatIsTooLong},
  {"doc wrap: always moves forward", asciiWrapAlwaysMovesForward},
  {"doc wrap (Thai): breaks between letter clusters", thaiWrapBreaksBetweenClusters},
  {"doc wrap (Thai): prefers word breaks", thaiWrapPrefersWordBreaks},
  {"doc wrap (Thai): leading vowel stays with its consonant", thaiWrapKeepsLeadingVowelWithItsConsonant},
  {"doc wrap (Thai): always moves forward, stays inside the text", thaiWrapAlwaysMovesForwardAndStaysInside},
  {"doc wrap (Thai): measured line length is limited", thaiWrapLimitsTheMeasuredLine},
  {"doc wrap: follows the build language", nextLineFollowsTheBuild},
  {"doc: line heights for both screens", lineHeights},
};

int main() { return runTests(TESTS); }
