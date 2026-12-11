// English -> Thai lookup for text typed in the firmware (Thai edition), with no Arduino or display code,
// so it also builds for the host tests (firmware/test/host). Include it in one source file only: it
// brings in the whole string table.
#pragma once
#include <ctype.h>
#include <stdint.h>
#include <string.h>
#include "th_strings.h"

// The Thai for this exact English text, or nullptr. TH_STR is sorted by strcmp order.
inline const char *thFind(const char *s) {
  int lo = 0, hi = TH_STR_N - 1;
  while (lo <= hi) {
    int m = (lo + hi) / 2;
    int c = strcmp(TH_STR[m].en, s);
    if (c == 0) return TH_STR[m].th;
    if (c < 0) lo = m + 1; else hi = m - 1;
  }
  return nullptr;
}

// Has at least one non-ASCII byte
inline bool thIsThai(const char *s) {
  for (; *s; s++) if ((uint8_t)*s >= 0x80) return true;
  return false;
}

// "6 arts." has no entry of its own, but " arts." does: keep the count and translate the end.
// Returns where the end starts in s (at its space) and sets thTail to its Thai, or returns nullptr when
// s does not start with a count or the end has no entry.
inline const char *thCountTail(const char *s, const char *&thTail) {
  if (!*s) return nullptr;
  for (const char *p = s + 1; *p; p++) {
    if (*p != ' ') continue;
    bool count = true;
    for (const char *q = s; q < p; q++) if (!isdigit((uint8_t)*q) && *q != '.' && *q != ',') { count = false; break; }
    if (!count) break;
    const char *tail = thFind(p);
    if (tail) { thTail = tail; return p; }
  }
  return nullptr;
}
