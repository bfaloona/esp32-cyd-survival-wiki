// NMEA sentence parser for the GPS module, with no Arduino or board code, so it also builds for the
// host tests (firmware/test/host). gps.cpp feeds it the serial bytes, and millis() when a line ends.
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "timecalc.h"

struct GpsFix {
  bool     valid;      // a position fix is currently held
  double   lat, lon;   // degrees, south and west negative
  float    altM;       // metres above sea level
  float    speedKmh;
  uint8_t  sats;       // satellites used
  uint32_t fixMs;      // millis() of the last good fix, 0 = never
  uint32_t sentences;  // valid NMEA sentences seen (0 = no GPS module talking)
  bool     phone;      // the position came from the phone browser, not a GPS module
  float    courseDeg;  // last direction of travel (true north = 0), only updated while moving
  uint32_t courseMs;   // millis() of that course, 0 = no course yet
};

// GPS time (UTC from the NMEA RMC sentence)
struct GpsTime {
  uint32_t epoch = 0, syncMs = 0;   // epoch seconds at the last stamp, and millis() then
  bool seen = false;
};

// The sentence being received, one byte at a time
struct NmeaLine {
  char line[100] = {};
  uint8_t len = 0;
};

inline int nmeaHex(char c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; }

// Splits an NMEA body in place at commas. Returns the number of fields.
inline int nmeaSplitFields(char *s, char **f, int max) {
  int n = 0; f[n++] = s;
  for (; *s && n < max; s++) if (*s == ',') { *s = 0; f[n++] = s + 1; }
  return n;
}

// ddmm.mmmm + hemisphere -> signed degrees
inline double nmeaToDeg(const char *v, const char *hemi) {
  if (!*v) return 0;
  double raw = atof(v); int deg = (int)(raw / 100);
  double d = deg + (raw - deg * 100) / 60.0;
  return (*hemi == 'S' || *hemi == 'W') ? -d : d;
}

inline void nmeaHandle(char *s, GpsFix &fix, GpsTime &time, uint32_t nowMs) {   // s = text between '$' and '*'
  char *f[20]; int n = nmeaSplitFields(s, f, 20);
  const char *t = f[0];
  if (strlen(t) < 5) return;
  t += 2;                                          // skip talker (GP, GN, GL...)
  if (!strncmp(t, "GGA", 3) && n >= 10) {
    int q = atoi(f[6]);
    fix.sats = atoi(f[7]);
    if (q > 0 && *f[2] && *f[4]) {
      fix.lat = nmeaToDeg(f[2], f[3]); fix.lon = nmeaToDeg(f[4], f[5]);
      fix.altM = atof(f[9]); fix.valid = true; fix.fixMs = nowMs;
    } else fix.valid = false;
  } else if (!strncmp(t, "RMC", 3) && n >= 8) {
    if (*f[2] == 'A') {
      fix.speedKmh = atof(f[7]) * 1.852f;
      if (n >= 9 && *f[8] && fix.speedKmh >= 2.0f) { fix.courseDeg = atof(f[8]); fix.courseMs = nowMs | 1; }   // heading only means something while moving
      if (n >= 10 && strlen(f[1]) >= 6 && strlen(f[9]) == 6) {          // hhmmss.ss and ddmmyy
        int hh = (f[1][0] - '0') * 10 + (f[1][1] - '0'), mi = (f[1][2] - '0') * 10 + (f[1][3] - '0'), ss = (f[1][4] - '0') * 10 + (f[1][5] - '0');
        int dd = (f[9][0] - '0') * 10 + (f[9][1] - '0'), mo = (f[9][2] - '0') * 10 + (f[9][3] - '0'), yy = 2000 + (f[9][4] - '0') * 10 + (f[9][5] - '0');
        if (hh < 24 && mi < 60 && ss < 61 && dd >= 1 && dd <= 31 && mo >= 1 && mo <= 12) {
          time.epoch = (uint32_t)daysFromCivil(yy, mo, dd) * 86400UL + hh * 3600UL + mi * 60UL + ss;
          time.syncMs = nowMs; time.seen = true;
        }
      }
    }
  }
}

// A whole line has arrived. A line with a good checksum counts as a sentence, even if it is a type the
// parser does not use.
inline void nmeaEndOfLine(NmeaLine &in, GpsFix &fix, GpsTime &time, uint32_t nowMs) {
  char *line = in.line;
  line[in.len] = 0; in.len = 0;
  if (line[0] != '$') return;
  char *star = strchr(line, '*');
  if (!star || !star[1] || !star[2]) return;
  uint8_t sum = 0; for (char *p = line + 1; p < star; p++) sum ^= (uint8_t)*p;
  int hi = nmeaHex(star[1]), lo = nmeaHex(star[2]);
  if (hi < 0 || lo < 0 || sum != (uint8_t)(hi * 16 + lo)) return;   // bad checksum: ignore
  *star = 0; fix.sentences++;
  nmeaHandle(line + 1, fix, time, nowMs);
}

// Adds one received byte. Returns true when a whole line is waiting: call nmeaEndOfLine next.
inline bool nmeaAdd(NmeaLine &in, char c) {
  if (c == '\n' || c == '\r') return in.len != 0;
  if (in.len < sizeof(in.line) - 1) in.line[in.len++] = c;
  else in.len = 0;                                   // overlong line: drop it
  return false;
}

#define GPS_STALE_MS 10000     // a module fix older than this no longer counts
#define PHONE_FRESH_MS 45000   // a position from the phone's browser is used for this long

inline bool gpsFixStale(const GpsFix &fix, uint32_t nowMs) { return fix.valid && nowMs - fix.fixMs > GPS_STALE_MS; }
inline bool gpsPhoneFresh(uint32_t phoneMs, uint32_t nowMs) { return phoneMs && nowMs - phoneMs <= PHONE_FRESH_MS; }
inline uint32_t gpsEpochNow(const GpsTime &time, uint32_t nowMs) { return time.epoch + (nowMs - time.syncMs) / 1000; }
