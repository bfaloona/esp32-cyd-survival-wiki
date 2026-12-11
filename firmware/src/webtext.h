// Text rules for the phone pages (escaping, the chat name, map file paths), with no Arduino or web server
// code, so they also build for the host tests (firmware/test/host).
// The functions that build text are templates on the string type: the firmware uses Arduino's String and
// the tests use std::string. Both only need `+=` with a char and length().
#pragma once
#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

// Adds s to o as the inside of a JSON string: quotes and backslashes escaped, control characters dropped.
template <class Str>
void jsonEscTo(Str &o, const char *s) {
  for (; *s; s++) {
    if (*s == '"' || *s == '\\') { o += '\\'; o += *s; }
    else if ((unsigned char)*s >= 32) o += *s;
  }
}

// Adds s to o with form encoding undone: '+' is a space and %XX is one byte.
template <class Str>
void urlDecodeTo(Str &o, const char *s) {
  for (; *s; s++) {
    if (*s == '+') o += ' ';
    else if (*s == '%' && isxdigit((unsigned char)s[1]) && isxdigit((unsigned char)s[2])) {
      char h[3] = {s[1], s[2], 0};
      o += (char)strtol(h, nullptr, 16);
      s += 2;
    } else o += *s;
  }
}

// Adds the len bytes of s to o with the characters that have a meaning in a Wi-Fi QR code escaped.
template <class Str>
void qrEscapeTo(Str &o, const char *s, size_t len) {
  for (size_t i = 0; i < len; i++) {
    char c = s[i];
    if (c == '\\' || c == ';' || c == ',' || c == ':' || c == '"') o += '\\';
    o += c;
  }
}

// Adds the characters of `from` (fromLen bytes) that a chat name may hold, until the name has maxLen
// characters.
template <class Str>
void chatNameTo(Str &name, const char *from, size_t fromLen, size_t maxLen) {
  for (size_t i = 0; i < fromLen && name.length() < maxLen; i++) {
    char c = from[i];
    if (isalnum((unsigned char)c) || c == ' ' || c == '.' || c == '_' || c == '-') name += c;
  }
}

#define CHAT_TEXT_MAX 50   // longest message a phone may send, in bytes

// True for the only files a phone may read from the maps folder: /maps/center.txt and a map tile,
// /maps/{zoom}/{x}/{y}.jpg with numbers only. The folder also holds the board's own GPS track and
// waypoints, so this lists what is allowed instead of what is not: FAT would open "TRACK.CSV",
// "track.csv." and the short name "WAYPOI~1.TXT" as the same files.
inline bool webMapFileOk(const char *path) {
  if (strncmp(path, "/maps/", 6) != 0) return false;
  const char *p = path + 6;
  if (strcmp(p, "center.txt") == 0) return true;
  for (int part = 0; part < 3; part++) {
    int digits = 0;
    while (isdigit((unsigned char)*p)) { p++; digits++; }
    if (digits < 1 || digits > 7) return false;      // zoom 18 has tile numbers up to 262143
    if (part < 2 && *p++ != '/') return false;
  }
  return strcmp(p, ".jpg") == 0;
}

// The SD card path for a /maps/... request, without its query string. False when the request is not for
// a file that webMapFileOk allows, or is too long for `path`.
inline bool webMapPath(const char *uri, char *path, size_t cap) {
  size_t n = 0;
  while (n + 1 < cap && uri[n]) { path[n] = uri[n]; n++; }   // as much of the request as fits
  path[n] = 0;
  char *qm = strchr(path, '?');
  if (qm) *qm = 0;
  return strlen(uri) < cap && webMapFileOk(path);
}

// Each secure connection holds about 40 KB, and three are allowed. A new one is kept only when this much
// memory stays free for the rest of the firmware (the Wi-Fi stack, the plain web server, text building).
// The value is a low guess, not measured on a board: too high would stop the secure pages.
#define HTTPS_KEEP_FREE 24576
inline bool webHttpsRoom(size_t freeBytes) { return freeBytes >= HTTPS_KEEP_FREE; }

// A position posted by the phone's map page: inside the globe, and not the 0,0 a browser sends for "unknown".
inline bool webPosOk(double lat, double lon) {
  return fabs(lat) <= 90.0 && fabs(lon) <= 180.0 && !(lat == 0.0 && lon == 0.0);
}
