// Host unit tests for firmware/src/timecalc.h: the calendar, clock, sun and sunset alarm maths used by
// the clock, GPS and alarm screens (main.cpp) and by the GPS parser.
#include <cstring>

#include "host_check.h"
#include "timecalc.h"

static void daysFromCivilMatchesTheCalendar() {
  CHECK(daysFromCivil(1970, 1, 1) == 0);
  CHECK(daysFromCivil(1969, 12, 31) == -1);
  CHECK(daysFromCivil(2000, 2, 29) == 11016);
  CHECK(daysFromCivil(2000, 3, 1) == 11017);
  CHECK(daysFromCivil(2026, 12, 10) == 20797);
  CHECK(daysFromCivil(2099, 12, 31) == 47481);
}

static void civilDatesRoundTrip() {
  // Every day from 1999 to 2101: this crosses 2000 (a leap year) and 2100 (not one).
  int y = 1999, m = 1, d = 1;
  static const int LEN[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  for (int32_t day = daysFromCivil(1999, 1, 1); y < 2102; day++) {
    int yy, mm, dd;
    civilFromDays(day, yy, mm, dd);
    CHECK(yy == y && mm == m && dd == d);
    CHECK(daysFromCivil(y, m, d) == day);
    bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
    if (++d > LEN[m - 1] + (m == 2 && leap ? 1 : 0)) { d = 1; if (++m > 12) { m = 1; y++; } }
    if (checksFailed) return;
  }
}

static void localTimeAppliesTheZone() {
  LocalTime L = localFromEpoch(1796941815u, 0);       // 2026-12-10 22:30:15 UTC, a Thursday
  CHECK(L.y == 2026 && L.mo == 12 && L.d == 10 && L.h == 22 && L.mi == 30 && L.s == 15);
  CHECK(L.wday == 4);                                 // 0 = Sunday
  L = localFromEpoch(1796941815u, -8);
  CHECK(L.d == 10 && L.h == 14 && L.wday == 4);
  L = localFromEpoch(1796941815u, 7);                 // past midnight: the date and the weekday move on
  CHECK(L.d == 11 && L.h == 5 && L.wday == 5);
  L = localFromEpoch(1709251199u, 1);                 // 2024-02-29 23:59:59 UTC + 1 h
  CHECK(L.y == 2024 && L.mo == 3 && L.d == 1 && L.h == 0 && L.mi == 59 && L.s == 59);
}

static void localTimeBeforeTheEpoch() {
  LocalTime L = localFromEpoch(3600, -8);             // 1970-01-01 01:00 UTC is still 1969 in the west
  CHECK(L.y == 1969 && L.mo == 12 && L.d == 31 && L.h == 17 && L.mi == 0 && L.s == 0);
  CHECK(L.wday == 3);                                 // a Wednesday
}

static void zoneFromLongitude() {
  CHECK(tzHoursFromLon(0) == 0);
  CHECK(tzHoursFromLon(-74.0) == -5);
  CHECK(tzHoursFromLon(100.5) == 7);
  CHECK(tzHoursFromLon(7.4) == 0 && tzHoursFromLon(7.6) == 1);
  CHECK(tzHoursFromLon(180) == 12 && tzHoursFromLon(-180) == -12);
}

static void clockText() {
  char b[TIME_TEXT_LEN];
  struct { int h, mi, s; const char *h24, *h24s, *h12, *h12s; } cases[] = {
    {0, 5, 9, "00:05", "00:05:09", "12:05 AM", "12:05:09 AM"},
    {9, 0, 0, "09:00", "09:00:00", "9:00 AM", "9:00:00 AM"},
    {12, 0, 0, "12:00", "12:00:00", "12:00 PM", "12:00:00 PM"},
    {13, 30, 15, "13:30", "13:30:15", "1:30 PM", "1:30:15 PM"},
    {23, 59, 59, "23:59", "23:59:59", "11:59 PM", "11:59:59 PM"},
  };
  for (auto &c : cases) {
    fmtClock(b, sizeof(b), c.h, c.mi, c.s, false, true);  CHECK(!strcmp(b, c.h24));
    fmtClock(b, sizeof(b), c.h, c.mi, c.s, true, true);   CHECK(!strcmp(b, c.h24s));
    fmtClock(b, sizeof(b), c.h, c.mi, c.s, false, false); CHECK(!strcmp(b, c.h12));
    fmtClock(b, sizeof(b), c.h, c.mi, c.s, true, false);  CHECK(!strcmp(b, c.h12s));
  }
}

static void zoneLabelAndDurationText() {
  char b[TIME_TEXT_LEN];
  fmtTzLabel(b, sizeof(b), 0, false, false);   CHECK(!strcmp(b, "UTC+0"));
  fmtTzLabel(b, sizeof(b), -8, false, true);   CHECK(!strcmp(b, "UTC-8 (auto)"));
  fmtTzLabel(b, sizeof(b), 7, true, false);    CHECK(!strcmp(b, "UTC+7 DST"));
  fmtTzLabel(b, sizeof(b), -11, true, true);   CHECK(!strcmp(b, "UTC-11 DST (auto)"));   // the longest label
  CHECK(strlen(b) < TIME_TEXT_LEN);
  fmtHMS(b, sizeof(b), 0);        CHECK(!strcmp(b, "0:00:00"));
  fmtHMS(b, sizeof(b), 3725);     CHECK(!strcmp(b, "1:02:05"));
  fmtHMS(b, sizeof(b), 359999);   CHECK(!strcmp(b, "99:59:59"));
}

// ---------- sun ----------
static const double LON_LAT = 51.5074, LON_LON = -0.1278;   // London, time zone UTC+0
static const double WEST_LAT = 40.0, WEST_LON = -105.0;      // a point seven time zones west
static const uint32_t JUN21 = 1782000000u;            // 2026-06-21 00:00:00 UTC
static const uint32_t DEC21_NOON = 1797854400u;       // 2026-12-21 12:00:00 UTC
static const uint32_t MAR20_NOON = 1774008000u;       // 2026-03-20 12:00:00 UTC, the day of the equinox

static void sunIsOverheadAtTheEquatorAtEquinox() {
  double az, alt;
  sunPos(MAR20_NOON, 0, 0, az, alt);
  CHECK(alt > 87.0);                                   // noon UTC on the Greenwich meridian
  sunPos(MAR20_NOON + 12 * 3600, 0, 0, az, alt);
  CHECK(alt < -87.0);                                  // and straight below at midnight
  sunPos(MAR20_NOON - 5 * 3600, 0, 0, az, alt);        // 07:00: morning sun in the east
  CHECK(alt > 0 && alt < 30);
  CHECK_NEAR(az, 90.0, 3.0);
  sunPos(MAR20_NOON + 5 * 3600, 0, 0, az, alt);        // 17:00: evening sun in the west
  CHECK_NEAR(az, 270.0, 3.0);
}

static void sunNoonHeightFollowsTheSeason() {
  double az, alt;
  sunPos(JUN21 + 12 * 3600 + 120, LON_LAT, LON_LON, az, alt);   // about solar noon in London
  CHECK_NEAR(alt, 90.0 - LON_LAT + 23.44, 0.5);
  CHECK_NEAR(az, 180.0, 4.0);
  sunPos(DEC21_NOON, LON_LAT, LON_LON, az, alt);
  CHECK_NEAR(alt, 90.0 - LON_LAT - 23.44, 0.5);
}

static void sunriseAndSunsetInLondon() {
  // Published times for London on the June solstice: sunrise 03:43 and sunset 20:21 UTC. The firmware's
  // times are "good to a few minutes", so the test allows 10.
  uint32_t rise, set;
  bool up;
  sunTimes(JUN21 + 12 * 3600, LON_LAT, LON_LON, 0, rise, set, up);
  CHECK_NEAR((double)rise, (double)(JUN21 + 3 * 3600 + 43 * 60), 600);
  CHECK_NEAR((double)set, (double)(JUN21 + 20 * 3600 + 21 * 60), 600);
  CHECK(up);
  sunTimes(JUN21 + 2 * 3600, LON_LAT, LON_LON, 0, rise, set, up);   // 02:00, the same day
  CHECK(!up);
  CHECK_NEAR((double)rise, (double)(JUN21 + 3 * 3600 + 43 * 60), 600);
}

static void sunTimesUseTheLocalDay() {
  // 06:00 UTC on June 21 is still June 20 seven zones west, so the times are for the day before.
  uint32_t rise, set, rise2, set2;
  bool up;
  sunTimes(JUN21 + 6 * 3600, WEST_LAT, WEST_LON, -7, rise, set, up);
  sunTimes(JUN21 + 20 * 3600, WEST_LAT, WEST_LON, -7, rise2, set2, up);
  CHECK_NEAR((double)(rise2 - rise), 86400.0, 300);
  CHECK(rise < JUN21 + 6 * 3600 && set < JUN21 + 6 * 3600);
}

static void polarDayAndNightHaveNoSunriseOrSunset() {
  uint32_t rise, set;
  bool up;
  sunTimes(DEC21_NOON, 69.65, 18.96, 1, rise, set, up);          // Tromso in midwinter
  CHECK(rise == 0 && set == 0 && !up);
  sunTimes(JUN21 + 12 * 3600, 69.65, 18.96, 1, rise, set, up);   // and at midsummer
  CHECK(rise == 0 && set == 0 && up);
}

// ---------- sunset alarm ----------
static void alarmWindow() {
  const uint32_t set = 1000000, lead = 3600;
  CHECK(!alarmDue(set - lead - 1, set, lead, -1, 5, 0));
  CHECK(alarmDue(set - lead, set, lead, -1, 5, 0));    // the lead time before sunset
  CHECK(alarmDue(set, set, lead, -1, 5, 0));
  CHECK(alarmDue(set + 1799, set, lead, -1, 5, 0));
  CHECK(!alarmDue(set + 1800, set, lead, -1, 5, 0));   // 30 minutes after sunset it is too late to warn
}

static void alarmSoundsOnceADayUnlessSnoozed() {
  const uint32_t set = 1000000, lead = 3600, now = set - 600;
  CHECK(alarmDue(now, set, lead, 4, 5, 0));            // last sounded yesterday
  CHECK(!alarmDue(now, set, lead, 5, 5, 0));           // already sounded today
  CHECK(!alarmDue(now, set, lead, 5, 5, now + 1));     // snoozed, not yet over
  CHECK(alarmDue(now, set, lead, 5, 5, now));          // the snooze has run out
  CHECK(!alarmDue(set + 1800, set, lead, 5, 5, set));  // a snooze that ends after the window is dropped
}

static void alarmDayIsTheLocalDay() {
  CHECK(alarmLocalDay(1796941815u, 0) == 20797);       // 2026-12-10 22:30 UTC
  CHECK(alarmLocalDay(1796941815u, 2) == 20798);       // already the 11th two zones east
  CHECK(alarmLocalDay(1796941815u, -8) == 20797);
}

static const Test TESTS[] = {
  {"time: days from a date match the calendar", daysFromCivilMatchesTheCalendar},
  {"time: every date from 1999 to 2101 round trips", civilDatesRoundTrip},
  {"time: local time applies the zone", localTimeAppliesTheZone},
  {"time: local time before 1970", localTimeBeforeTheEpoch},
  {"time: zone from longitude", zoneFromLongitude},
  {"time: clock text, 12 and 24 hour", clockText},
  {"time: zone label and duration text", zoneLabelAndDurationText},
  {"sun: overhead at the equator at equinox", sunIsOverheadAtTheEquatorAtEquinox},
  {"sun: noon height follows the season", sunNoonHeightFollowsTheSeason},
  {"sun: sunrise and sunset in London", sunriseAndSunsetInLondon},
  {"sun: times are for the local day", sunTimesUseTheLocalDay},
  {"sun: polar day and night", polarDayAndNightHaveNoSunriseOrSunset},
  {"alarm: window around sunset", alarmWindow},
  {"alarm: once a day unless snoozed", alarmSoundsOnceADayUnlessSnoozed},
  {"alarm: day number is the local day", alarmDayIsTheLocalDay},
};

int main() { return runTests(TESTS); }
