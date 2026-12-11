// Calendar, clock and sun maths with no Arduino or board code, so it also builds for the host tests
// (firmware/test/host). The callers pass in the time zone offset and the clock style.
#pragma once
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

// days since 1970-01-01 for a civil date (Howard Hinnant's algorithm)
inline int32_t daysFromCivil(int y, int m, int d) {
  y -= m <= 2;
  int era = (y >= 0 ? y : y - 399) / 400;
  unsigned yoe = (unsigned)(y - era * 400);
  unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (int)doe - 719468;
}

inline void civilFromDays(int32_t z, int &y, int &m, int &d) {
  z += 719468;
  int32_t era = (z >= 0 ? z : z - 146096) / 146097;
  unsigned doe = (unsigned)(z - era * 146097);
  unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  y = (int)yoe + era * 400;
  unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  unsigned mp = (5 * doy + 2) / 153;
  d = (int)(doy - (153 * mp + 2) / 5 + 1);
  m = (int)(mp < 10 ? mp + 3 : mp - 9);
  y += (m <= 2);
}

// The automatic time zone: one hour for every 15 degrees of longitude.
inline int tzHoursFromLon(double lon) { return (int)lround(lon / 15.0); }

struct LocalTime { int y, mo, d, h, mi, s, wday; };
inline LocalTime localFromEpoch(uint32_t epochUtc, int offsetHours) {
  int64_t t = (int64_t)epochUtc + (int64_t)offsetHours * 3600;
  int32_t days = (int32_t)(t / 86400);
  int32_t rem = (int32_t)(t - (int64_t)days * 86400);
  if (rem < 0) { rem += 86400; days--; }
  LocalTime L;
  civilFromDays(days, L.y, L.mo, L.d);
  L.h = rem / 3600; L.mi = (rem % 3600) / 60; L.s = rem % 60;
  L.wday = (int)((days + 4) % 7); if (L.wday < 0) L.wday += 7;
  return L;
}

#define TIME_TEXT_LEN 24   // room for every text the functions below write

inline void fmtClockTo(char *b, size_t cap, int h, int mi, int s, bool withSec, bool clock24) {
  if (clock24) {
    if (withSec) snprintf(b, cap, "%02d:%02d:%02d", h, mi, s); else snprintf(b, cap, "%02d:%02d", h, mi);
  } else {
    int hh = h % 12 == 0 ? 12 : h % 12; const char *ap = h < 12 ? "AM" : "PM";
    if (withSec) snprintf(b, cap, "%d:%02d:%02d %s", hh, mi, s, ap); else snprintf(b, cap, "%d:%02d %s", hh, mi, ap);
  }
}

inline void fmtTzLabelTo(char *b, size_t cap, int offsetHours, bool dst, bool automatic) {
  snprintf(b, cap, "UTC%s%d%s%s", offsetHours < 0 ? "-" : "+", abs(offsetHours), dst ? " DST" : "", automatic ? " (auto)" : "");
}

inline void fmtHMSTo(char *b, size_t cap, uint32_t s) {
  snprintf(b, cap, "%u:%02u:%02u", (unsigned)(s / 3600), (unsigned)((s % 3600) / 60), (unsigned)(s % 60));
}

// ---- where the sun is: the same maths as the phone Tools page ----
inline void sunPos(double unixSec, double lat, double lon, double &az, double &alt) {
  const double R = M_PI / 180.0;
  double d = unixSec / 86400.0 + 2440587.5 - 2451545.0;
  double g = fmod(357.529 + 0.98560028 * d, 360.0), q = fmod(280.459 + 0.98564736 * d, 360.0);
  double L = fmod(q + 1.915 * sin(g * R) + 0.020 * sin(2 * g * R), 360.0), e = 23.439 - 0.00000036 * d;
  double ra = atan2(cos(e * R) * sin(L * R), cos(L * R)) / R, dec = asin(sin(e * R) * sin(L * R));
  double gm = fmod(18.697374558 + 24.06570982441908 * d, 24.0);
  double lst = fmod(fmod(gm * 15.0 + lon, 360.0) + 360.0, 360.0), H = (lst - ra) * R, la = lat * R;
  alt = asin(sin(la) * sin(dec) + cos(la) * cos(dec) * cos(H)) / R;
  az = fmod(atan2(sin(H), cos(H) * sin(la) - tan(dec) * cos(la)) / R + 180.0 + 360.0, 360.0);
}

// sunrise and sunset (UTC epoch, 0 = none) for the local day that contains `nowUtc`
inline void sunTimes(uint32_t nowUtc, double lat, double lon, int offsetHours, uint32_t &rise, uint32_t &set, bool &up) {
  rise = set = 0;
  int64_t off = (int64_t)offsetHours * 3600;
  int64_t day0 = ((int64_t)nowUtc + off) / 86400 * 86400 - off;      // local midnight, as UTC
  double az, alt, prev;
  sunPos((double)day0, lat, lon, az, prev);
  for (int m = 5; m <= 1440; m += 5) {
    double t = (double)day0 + m * 60.0;
    sunPos(t, lat, lon, az, alt);
    if (prev < -0.833 && alt >= -0.833 && !rise) rise = (uint32_t)(t - 150);   // good to a few minutes
    if (prev >= -0.833 && alt < -0.833 && !set) set = (uint32_t)(t - 150);
    prev = alt;
  }
  sunPos((double)nowUtc, lat, lon, az, alt);
  up = alt > -0.833;
}

// ---- sunset turn-back alarm ----
// The local day number, so the alarm sounds once a day.
inline int32_t alarmLocalDay(uint32_t epochUtc, int offsetHours) {
  return (int32_t)(((int64_t)epochUtc + (int64_t)offsetHours * 3600) / 86400);
}

// True when the alarm should sound now: inside the window from `leadS` seconds before sunset to 30 minutes
// after it, and not already sounded today unless a snooze has run out (snoozeEp 0 = no snooze).
inline bool alarmDue(uint32_t ep, uint32_t set, uint32_t leadS, int32_t lastDay, int32_t today, uint32_t snoozeEp) {
  bool inWindow = ep + leadS >= set && ep < set + 1800;
  bool fresh = lastDay != today || (snoozeEp && ep >= snoozeEp);
  return inWindow && fresh;
}
