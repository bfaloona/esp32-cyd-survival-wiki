// Line parsing for the SD card's text files (catalogs, config.txt), with no Arduino code, so it also
// builds for the host tests (firmware/test/host). The functions do not copy text: they give back the
// position of each piece inside the caller's line, so no length limit is added here.
#pragma once
#include <ctype.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

struct TextSpan { int start, len; };   // line[start .. start + len)

// The span without the white space at its two ends (the same characters Arduino's String::trim removes).
inline TextSpan textTrim(const char *line, TextSpan s) {
  while (s.len > 0 && isspace((unsigned char)line[s.start])) { s.start++; s.len--; }
  while (s.len > 0 && isspace((unsigned char)line[s.start + s.len - 1])) s.len--;
  return s;
}

// Steps through the tab-separated fields of a line. Start with pos = 0; each call gives the next field,
// trimmed, and moves pos past it. Returns false when the line has no more fields. An empty line has one
// empty field, and a line that ends with a tab has an empty last field.
inline bool tabNext(const char *line, int &pos, TextSpan &field) {
  if (pos < 0) return false;
  int end = pos;
  while (line[end] && line[end] != '\t') end++;
  field = textTrim(line, {pos, end - pos});
  pos = line[end] ? end + 1 : -1;                    // -1: that was the last field
  return true;
}

// ---- config.txt: "key = value" lines, '#' starts a comment line ----
#define CFG_SSID_MAX 31       // longest Wi-Fi name, in bytes
#define CFG_PASSWORD_MAX 63   // longest Wi-Fi password, in bytes
#define CFG_MESHKEY_MAX 63    // longest mesh group key, in bytes

// Splits one line at its first '='. False for a blank line, a comment and a line with no '='.
inline bool cfgSplitLine(const char *line, TextSpan &key, TextSpan &val) {
  TextSpan l = textTrim(line, {0, (int)strlen(line)});
  if (!l.len || line[l.start] == '#') return false;
  const char *eq = (const char *)memchr(line + l.start, '=', l.len);
  if (!eq) return false;
  int e = (int)(eq - line);
  key = textTrim(line, {l.start, e - l.start});
  val = textTrim(line, {e + 1, l.start + l.len - (e + 1)});
  return true;
}

// What a Wi-Fi password of this length means. WPA2 needs 8 or more characters. A shorter one must not
// give an open network: the user asked for a password.
enum WifiPass : uint8_t { WIFI_PASS_OPEN, WIFI_PASS_SET, WIFI_PASS_SHORT };
inline WifiPass wifiPassKind(size_t len) { return !len ? WIFI_PASS_OPEN : len >= 8 ? WIFI_PASS_SET : WIFI_PASS_SHORT; }

// True when the key of a config line is `name` (lower case), capitals ignored. Used for the two secrets:
// a line "Password=" or "Meshkey=" that is dropped gives an open network or a mesh with no key, with no
// message. The other keys stay lower case only.
inline bool cfgKeyIs(const char *k, int len, const char *name) {
  if ((int)strlen(name) != len) return false;
  for (int i = 0; i < len; i++) if ((k[i] >= 'A' && k[i] <= 'Z' ? k[i] + 32 : k[i]) != name[i]) return false;
  return true;
}

enum CfgKey : uint8_t { CFG_NONE, CFG_SSID, CFG_PASSWORD, CFG_CHANNEL, CFG_MESHKEY };

// What one config.txt line sets. For CFG_SSID, CFG_PASSWORD and CFG_MESHKEY, val is the new text, already cut to the
// longest length allowed. For CFG_CHANNEL, channel is the new channel. CFG_NONE: the line changes nothing
// (an unknown key, an empty Wi-Fi name, or a channel outside 1 to 11).
inline CfgKey cfgParseLine(const char *line, TextSpan &val, int &channel) {
  TextSpan key;
  if (!cfgSplitLine(line, key, val)) return CFG_NONE;
  const char *k = line + key.start;
  if (key.len == 4 && !memcmp(k, "ssid", 4)) {
    if (!val.len) return CFG_NONE;
    if (val.len > CFG_SSID_MAX) val.len = CFG_SSID_MAX;
    return CFG_SSID;
  }
  if (cfgKeyIs(k, key.len, "password")) {   // an empty password is allowed: it means an open network
    if (val.len > CFG_PASSWORD_MAX) val.len = CFG_PASSWORD_MAX;
    return CFG_PASSWORD;
  }
  if (cfgKeyIs(k, key.len, "meshkey")) {    // an empty key is allowed: it means no group key
    if (val.len > CFG_MESHKEY_MAX) val.len = CFG_MESHKEY_MAX;
    return CFG_MESHKEY;
  }
  if (key.len == 7 && !memcmp(k, "channel", 7)) {
    int c = (int)atol(line + val.start);              // val runs to the end of the line, so atol stops in the right place
    if (c < 1 || c > 11) return CFG_NONE;
    channel = c;
    return CFG_CHANNEL;
  }
  return CFG_NONE;
}

// "#rrggbb" -> red, green and blue. False when the text is too short or has no '#'.
inline bool hexRgb(const char *h, uint8_t &r, uint8_t &g, uint8_t &b) {
  if (strlen(h) < 7 || h[0] != '#') return false;
  long v = strtol(h + 1, nullptr, 16);
  r = (v >> 16) & 0xFF; g = (v >> 8) & 0xFF; b = v & 0xFF;
  return true;
}
