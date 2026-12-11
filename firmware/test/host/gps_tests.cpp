// Host unit tests for firmware/src/nmea.h: the GPS sentence parser that gps.cpp feeds from the serial port.
#include <cstdlib>
#include <cstring>

#include "host_check.h"
#include "nmea.h"

// One received byte, handled the way gpsLoop in gps.cpp does.
static void feedByte(NmeaLine &in, char c, GpsFix &fix, GpsTime &time, uint32_t nowMs) {
  if (nmeaAdd(in, c)) nmeaEndOfLine(in, fix, time, nowMs);
}

struct Gps {
  NmeaLine in = {};
  GpsFix fix = {};
  GpsTime time = {};

  void feed(const char *text, uint32_t nowMs) {
    for (const char *p = text; *p; p++) feedByte(in, *p, fix, time, nowMs);
  }
};

// The classic example sentences, with checksums worked out separately from the parser.
#define GGA_MUNICH "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47\r\n"
#define RMC_MUNICH "$GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*6A\r\n"

static void ggaGivesPosition() {
  Gps g;
  g.feed(GGA_MUNICH, 5000);
  CHECK(g.fix.valid);
  CHECK_NEAR(g.fix.lat, 48.1173, 1e-6);
  CHECK_NEAR(g.fix.lon, 11.516667, 1e-6);
  CHECK_NEAR(g.fix.altM, 545.4, 1e-3);
  CHECK(g.fix.sats == 8);
  CHECK(g.fix.fixMs == 5000);
  CHECK(g.fix.sentences == 1);
  CHECK(!g.time.seen);                       // GGA carries no date
}

static void southAndWestAreNegative() {
  Gps g;
  g.feed("$GNGGA,223015.00,3352.128,S,15112.558,W,1,11,0.8,58.2,M,,M,,*51\n", 1);
  CHECK(g.fix.valid);
  CHECK_NEAR(g.fix.lat, -33.8688, 1e-6);
  CHECK_NEAR(g.fix.lon, -151.2093, 1e-6);
  CHECK(g.fix.sats == 11);
}

static void ggaWithoutFixClearsValid() {
  Gps g;
  g.feed(GGA_MUNICH, 1000);
  g.feed("$GPGGA,123519,,,,,0,00,,,M,,M,,*6B\n", 2000);
  CHECK(!g.fix.valid);
  CHECK(g.fix.sats == 0);
  CHECK(g.fix.fixMs == 1000);                // the time of the last good fix stays
  CHECK(g.fix.sentences == 2);
}

static void rmcGivesSpeedCourseAndTime() {
  Gps g;
  g.feed("$GNRMC,223015.00,A,3352.128,S,15112.558,E,5.0,270.0,101226,,,A*5E\n", 7000);
  CHECK_NEAR(g.fix.speedKmh, 9.26, 1e-3);    // 5 knots
  CHECK_NEAR(g.fix.courseDeg, 270.0, 1e-3);
  CHECK(g.fix.courseMs == 7001);             // never 0: 0 means "no course yet"
  CHECK(g.time.seen);
  CHECK(g.time.epoch == 1796941815u);        // 2026-12-10 22:30:15 UTC
  CHECK(g.time.syncMs == 7000);
  CHECK(!g.fix.valid);                       // RMC alone does not give a position fix
}

static void rmcCourseNeedsMovement() {
  Gps g;
  g.feed("$GPRMC,123519,A,4807.038,N,01131.000,E,000.5,084.4,230394,003.1,W*6B\n", 100);
  CHECK_NEAR(g.fix.speedKmh, 0.926, 1e-3);
  CHECK(g.fix.courseMs == 0);                // under 2 km/h the heading is noise
  CHECK(g.time.seen);
}

static void rmcVoidIsIgnored() {
  Gps g;
  g.feed("$GPRMC,123519,V,,,,,,,230394,,*33\n", 100);
  CHECK(g.fix.sentences == 1);               // the sentence was good, it just has no data
  CHECK(!g.time.seen);
  CHECK(g.fix.speedKmh == 0);
}

static void rmcRejectsImpossibleClockAndDate() {
  Gps g;
  g.feed("$GPRMC,250000,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*60\n", 100);   // hour 25
  CHECK(!g.time.seen);
  g.feed("$GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,231394,003.1,W*6B\n", 100);   // month 13
  CHECK(!g.time.seen);
  CHECK(g.fix.sentences == 2);
  CHECK_NEAR(g.fix.speedKmh, 41.4848, 1e-3);  // the rest of the sentence still counts
}

static void rmcAcceptsLeapSecond() {
  Gps g;
  g.feed("$GPRMC,235960,A,4807.038,N,01131.000,E,022.4,,311299,,*3F\n", 100);
  CHECK(g.time.seen);
  CHECK(g.time.epoch == 4102444800u);        // 2099-12-31 23:59:60 = 2100-01-01 00:00:00
  CHECK(g.fix.courseMs == 0);                // empty course field
}

static void badChecksumIsDropped() {
  Gps g;
  g.feed("$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*48\r\n", 100);   // should be 47
  CHECK(!g.fix.valid);
  CHECK(g.fix.sentences == 0);
  g.feed("$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*4\r\n", 100);    // one digit
  g.feed("$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,\r\n", 100);      // no checksum
  g.feed("$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*4G\r\n", 100);   // not hex
  g.feed("GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47\r\n", 100);    // no '$'
  CHECK(g.fix.sentences == 0);
}

static void checksumAcceptsLowerCaseHex() {
  Gps g;
  g.feed("$GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*6a\n", 100);
  CHECK(g.fix.sentences == 1);
}

static void otherSentencesOnlyCount() {
  Gps g;
  g.feed("$GPGSV,3,1,11,03,03,111,00*4A\n", 100);
  CHECK(g.fix.sentences == 1);
  CHECK(!g.fix.valid);
  CHECK(!g.time.seen);
}

static void overlongLineIsDropped() {
  // The line buffer sits alone on the heap, so AddressSanitizer reports a write past the end of it.
  NmeaLine *in = (NmeaLine *)calloc(1, sizeof(NmeaLine));
  if (!in) abort();
  GpsFix fix = {};
  GpsTime time = {};
  feedByte(*in, '$', fix, time, 100);
  for (int i = 0; i < 300; i++) {            // three times the buffer
    feedByte(*in, 'x', fix, time, 100);
    CHECK(in->len < sizeof(in->line));
  }
  feedByte(*in, '\n', fix, time, 100);
  CHECK(fix.sentences == 0);
  for (const char *p = GGA_MUNICH; *p; p++) feedByte(*in, *p, fix, time, 200);   // the parser picks up again on the next line
  CHECK(fix.valid);
  CHECK(fix.sentences == 1);
  free(in);
}

static void splitFieldsStopsAtMax() {
  char s[] = "a,b,,d,e";
  char *f[3];
  CHECK(nmeaSplitFields(s, f, 3) == 3);
  CHECK_STR(f[0], "a");
  CHECK_STR(f[1], "b");
  CHECK_STR(f[2], ",d,e");              // the rest stays in the last field
  char t[] = "";
  CHECK(nmeaSplitFields(t, f, 3) == 1);
}

static void shortSentenceDoesNotReadPastFields() {
  Gps g;
  GpsFix before = g.fix;
  char a[] = "GPGGA,1,2";                    // too few fields for a GGA
  nmeaHandle(a, g.fix, g.time, 100);
  char b[] = "GGA";                          // shorter than a talker plus a type
  nmeaHandle(b, g.fix, g.time, 100);
  char c[] = "GPRMC,123519,A";               // too few fields for an RMC
  nmeaHandle(c, g.fix, g.time, 100);
  CHECK(!memcmp(&before, &g.fix, sizeof(before)));
}

static void staleAndFreshRules() {
  GpsFix f = {};
  f.valid = true; f.fixMs = 1000;
  CHECK(!gpsFixStale(f, 11000));
  CHECK(gpsFixStale(f, 11001));
  f.valid = false;
  CHECK(!gpsFixStale(f, 99999));
  CHECK(!gpsPhoneFresh(0, 5000));            // 0 = the phone never sent a position
  CHECK(gpsPhoneFresh(1, 45001));
  CHECK(!gpsPhoneFresh(1, 45002));
  CHECK(gpsPhoneFresh(0xFFFFFF00u, 0x100));  // millis() wrapped round between the two
  GpsTime t = {1000, 500, true};
  CHECK(gpsEpochNow(t, 500) == 1000);
  CHECK(gpsEpochNow(t, 2499) == 1001);
  CHECK(gpsEpochNow(t, 2500) == 1002);
}

static const Test TESTS[] = {
  {"nmea: GGA gives position, altitude and satellites", ggaGivesPosition},
  {"nmea: south and west are negative", southAndWestAreNegative},
  {"nmea: GGA with fix quality 0 clears the fix", ggaWithoutFixClearsValid},
  {"nmea: RMC gives speed, course and UTC time", rmcGivesSpeedCourseAndTime},
  {"nmea: RMC course needs 2 km/h", rmcCourseNeedsMovement},
  {"nmea: RMC with status V is ignored", rmcVoidIsIgnored},
  {"nmea: RMC with an impossible clock or date sets no time", rmcRejectsImpossibleClockAndDate},
  {"nmea: RMC accepts second 60", rmcAcceptsLeapSecond},
  {"nmea: bad or missing checksum is dropped", badChecksumIsDropped},
  {"nmea: checksum may be lower case hex", checksumAcceptsLowerCaseHex},
  {"nmea: other sentence types only count", otherSentencesOnlyCount},
  {"nmea: overlong line is dropped inside the buffer", overlongLineIsDropped},
  {"nmea: field split stops at the array size", splitFieldsStopsAtMax},
  {"nmea: short sentences change nothing", shortSentenceDoesNotReadPastFields},
  {"gps: stale fix, fresh phone position, running clock", staleAndFreshRules},
};

int main() { return runTests(TESTS); }
