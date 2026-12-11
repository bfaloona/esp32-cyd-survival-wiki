// Text clean-up and line wrapping for the article renderer, with no Arduino or display code, so it also
// builds for the host tests (firmware/test/host). doc.cpp passes in a function that measures text.
#pragma once
#include <stdint.h>
#include <string.h>
#include "utf8.h"

// ---------- UTF-8 -> ASCII (the built-in fonts only have ASCII) ----------
inline void docSanitizeAscii(char *s, int &len) {
  int w = 0;
  for (int r = 0; r < len;) {
    uint8_t c = (uint8_t)s[r];
    if (c < 0x80) { if (c != '\r') s[w++] = (char)c; r++; continue; }
    uint8_t c1 = r + 1 < len ? (uint8_t)s[r + 1] : 0;
    uint8_t c2 = r + 2 < len ? (uint8_t)s[r + 2] : 0;
    if (c == 0xC2 && c1 == 0xB0) { r += 2; continue; }                    // degree sign: dropped (212F)
    if (c == 0xC2 && c1 == 0xB5) { s[w++] = 'u'; r += 2; continue; }      // micro
    if (c == 0xC3 && c1 == 0x97) { s[w++] = 'x'; r += 2; continue; }      // multiply
    if (c == 0xC2 && c1 == 0xA0) { s[w++] = ' '; r += 2; continue; }      // nbsp
    if (c == 0xE2 && c1 == 0x80) {
      if (c2 == 0x98 || c2 == 0x99) s[w++] = '\'';
      else if (c2 == 0x9C || c2 == 0x9D) s[w++] = '"';
      else if (c2 == 0x93 || c2 == 0x94) s[w++] = '-';
      else if (c2 == 0xA2) s[w++] = '*';
      else if (c2 == 0xA6) { s[w++] = '.'; s[w++] = '.'; s[w++] = '.'; }
      else s[w++] = '?';
      r += 3; continue;
    }
    if (c == 0xE2 && c1 == 0x86 && c2 == 0x92) { s[w++] = '-'; s[w++] = '>'; r += 3; continue; }
    if (c == 0xE2 && c1 == 0x89 && c2 == 0x88) { s[w++] = '~'; r += 3; continue; }
    if (c == 0xE2 && c1 == 0x89 && c2 == 0xA5) { s[w++] = '>'; s[w++] = '='; r += 3; continue; }
    if (c == 0xE2 && c1 == 0x89 && c2 == 0xA4) { s[w++] = '<'; s[w++] = '='; r += 3; continue; }
    // unknown multi-byte character: skip it, show '?'
    int n = (c >= 0xF0) ? 4 : (c >= 0xE0) ? 3 : (c >= 0xC0) ? 2 : 1;
    s[w++] = '?';
    r += n;
  }
  len = w;
  s[len] = 0;
}

// The Thai glyph tables cover Thai, Latin and common punctuation: keep the text as it is, minus CR and a BOM.
inline void docSanitizeThai(char *s, int &len) {
  int w = 0;
  for (int r = (len >= 3 && (uint8_t)s[0] == 0xEF && (uint8_t)s[1] == 0xBB && (uint8_t)s[2] == 0xBF) ? 3 : 0; r < len; r++)
    if (s[r] != '\r') s[w++] = s[r];
  len = w;
  s[len] = 0;
}

// UTF-8 -> ASCII for the built-in fonts (Thai build: keeps UTF-8). s needs room for len + 1 bytes.
inline void docSanitize(char *s, int &len) {
#ifdef LANG_TH
  docSanitizeThai(s, len);
#else
  docSanitizeAscii(s, len);
#endif
}

// Remove inline Markdown (bold, code, links) so the text wraps cleanly.
inline void docStripInline(char *s, int &len) {
  int w = 0;
  for (int r = 0; r < len;) {
    char c = s[r];
    if ((c == '*' && r + 1 < len && s[r + 1] == '*') || (c == '_' && r + 1 < len && s[r + 1] == '_')) { r += 2; continue; }
    if (c == '`') { r++; continue; }
    if (c == '[' && (r == 0 || s[r - 1] != '!')) {
      // [text](url) -> text   (only when it all sits on one line)
      int close = -1, end = -1;
      for (int k = r + 1; k < len && s[k] != '\n'; k++) if (s[k] == ']') { close = k; break; }
      if (close > 0 && close + 1 < len && s[close + 1] == '(') {
        for (int k = close + 2; k < len && s[k] != '\n'; k++) if (s[k] == ')') { end = k; break; }
      }
      if (end > 0) {
        for (int k = r + 1; k < close; k++) s[w++] = s[k];
        r = end + 1;
        continue;
      }
    }
    s[w++] = c;
    r++;
  }
  len = w;
  s[len] = 0;
}

// Copies n bytes of b from start into tmp as a C string, cut to fit tmp. With utf8 set, the cut never
// falls inside a character.
inline const char *docSlice(char *tmp, int cap, const char *b, int start, int n, bool utf8) {
  if (n > cap - 1) {
    n = cap - 1;
    if (utf8) while (n > 0 && ((uint8_t)b[start + n] & 0xC0) == 0x80) n--;
  }
  memcpy(tmp, b + start, n);
  tmp[n] = 0;
  return tmp;
}

// ---------- line wrapping ----------
// Both functions find the next line of buf[pos..end) that fits `width`. `measure(start, n)` gives the
// drawn width of buf[start..start+n). They return false when only spaces are left; otherwise the line
// is buf[lineStart..lineEnd) and the next call starts at lineEnd.

// Breaks at spaces. One word wider than the line is cut by characters.
template <class Measure>
bool docNextLineAscii(const char *buf, int pos, int end, int width, Measure measure, int &lineStart, int &lineEnd) {
  while (pos < end && buf[pos] == ' ') pos++;
  if (pos >= end) return false;
  int lastFit = -1, p = pos;
  lineStart = pos;
  while (p < end) {
    int we = p;
    while (we < end && buf[we] != ' ') we++;
    if (measure(lineStart, we - lineStart) <= width) {
      lastFit = we;
      p = we;
      while (p < end && buf[p] == ' ') p++;
    } else break;
  }
  if (lastFit < 0) {  // one very long word: break it by characters
    int e = lineStart + 1;
    while (e < end && measure(lineStart, e + 1 - lineStart) <= width) e++;
    lastFit = e;
  }
  lineEnd = lastFit;
  return true;
}

#define DOC_THAI_LINE_BYTES 760   // longest Thai line measured in one go: it has to fit the renderer's slice buffer

// Thai has no spaces: lines break at a space, a zero width space (put between words by the translators) or a
// hyphen, and otherwise between letter clusters, so a vowel or tone mark is never left on its own.
template <class Measure>
bool docNextLineThai(const char *buf, int pos, int end, int width, Measure measure, int &lineStart, int &lineEnd) {
  while (pos < end && buf[pos] == ' ') pos++;
  if (pos >= end) return false;
  int lastFit = pos, lastBreak = -1, p = pos;
  lineStart = pos;
  while (p < end) {
    int next = utf8ClusterEnd(buf, end, p);
    if (next - lineStart > DOC_THAI_LINE_BYTES || measure(lineStart, next - lineStart) > width) break;
    lastFit = next;
    int cpPos = p;
    uint32_t cp = utf8Decode(buf, end, cpPos);
    if (cp == ' ' || cp == '\t' || cp == 0x200B || cp == '-') lastBreak = next;
    p = next;
  }
  if (lastFit < end && lastBreak > lineStart) lastFit = lastBreak;
  if (lastFit == lineStart) lastFit = utf8ClusterEnd(buf, end, lineStart);
  lineEnd = lastFit;
  return true;
}

template <class Measure>
bool docNextLine(const char *buf, int pos, int end, int width, Measure measure, int &lineStart, int &lineEnd) {
#ifdef LANG_TH
  return docNextLineThai(buf, pos, end, width, measure, lineStart, lineEnd);
#else
  return docNextLineAscii(buf, pos, end, width, measure, lineStart, lineEnd);
#endif
}

// ---------- line spacing ----------
enum DocStyle : uint8_t { S_H1, S_H2, S_BODY, S_WARN, S_WARNPAD, S_CAPTION, S_IMG, S_RULE, S_BULLET, S_MARK };

// Line height in pixels for the built-in fonts. `narrow` is the 240 pixel wide screen.
inline int docLineHeight(uint8_t s, bool narrow) {
  if (narrow) {
    switch (s) {
      case S_H1: return 28;
      case S_H2: return 24;
      case S_CAPTION: return 16;
      default: return 20;
    }
  } else {
    switch (s) {
      case S_H1: return 34;
      case S_H2: return 28;
      case S_CAPTION: return 18;
      default: return 22;
    }
  }
}
