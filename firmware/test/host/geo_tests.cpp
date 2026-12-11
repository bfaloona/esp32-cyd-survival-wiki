// Host unit tests for firmware/src/geo.h: distance, bearing, map tile and trip maths used by the map,
// radar, waypoint and trip screens (main.cpp).
#include <cstring>

#include "host_check.h"
#include "geo.h"

// Reference values worked out separately from the firmware (haversine on a 6371 km sphere).
static const double LON_LAT = 51.5074, LON_LON = -0.1278;   // London
static const double PAR_LAT = 48.8566, PAR_LON = 2.3522;    // Paris

static void distanceMatchesReference() {
  CHECK_NEAR(geoDistM(LON_LAT, LON_LON, PAR_LAT, PAR_LON), 343556.1, 1.0);
  CHECK_NEAR(geoDistM(0, 0, 1, 0), 111194.9, 0.1);            // one degree of latitude
  CHECK_NEAR(geoDistM(0, 0, 0, 1), 111194.9, 0.1);            // one degree of longitude on the equator
  CHECK(geoDistM(LON_LAT, LON_LON, LON_LAT, LON_LON) == 0);
  CHECK_NEAR(geoDistM(PAR_LAT, PAR_LON, LON_LAT, LON_LON), geoDistM(LON_LAT, LON_LON, PAR_LAT, PAR_LON), 1e-6);
}

static void distanceCrossesTheDateLine() {
  CHECK_NEAR(geoDistM(0, 179.5, 0, -179.5), 111194.9, 0.1);   // one degree apart, not 359
  CHECK_NEAR(geoDistM(90, 0, -90, 0), 6371000.0 * M_PI, 1.0); // pole to pole
}

static void bearingMatchesReference() {
  CHECK_NEAR(geoBearing(LON_LAT, LON_LON, PAR_LAT, PAR_LON), 148.1156, 0.001);
  CHECK_NEAR(geoBearing(PAR_LAT, PAR_LON, LON_LAT, LON_LON), 330.0211, 0.001);
  CHECK_NEAR(geoBearing(0, 0, 1, 0), 0.0, 1e-9);
  CHECK_NEAR(geoBearing(0, 0, 0, 1), 90.0, 1e-9);
  CHECK_NEAR(geoBearing(0, 0, -1, 0), 180.0, 1e-9);
  CHECK_NEAR(geoBearing(0, 0, 0, -1), 270.0, 1e-9);           // never negative
}

static void cardinalNames() {
  struct { double deg; const char *want; } cases[] = {
    {0, "N"}, {22.4, "N"}, {22.5, "NE"}, {45, "NE"}, {90, "E"}, {135, "SE"}, {180, "S"},
    {225, "SW"}, {270, "W"}, {315, "NW"}, {337.4, "NW"}, {337.5, "N"}, {359.9, "N"}, {360, "N"},
  };
  for (auto &c : cases) CHECK(!strcmp(cardinal(c.deg), c.want));
}

static void distanceText() {
  char b[GEO_TEXT_LEN];
  struct { double m; const char *metric; const char *imperial; } cases[] = {
    {0, "0 m", "0 ft"},
    {12.4, "12 m", "41 ft"},
    {304.7, "305 m", "1000 ft"},              // 999.7 ft rounds up to 1000
    {304.9, "305 m", "0.2 mi"},
    {999.4, "999 m", "0.6 mi"},
    {1000, "1.0 km", "0.6 mi"},
    {12345, "12.3 km", "7.7 mi"},
    {99999, "100.0 km", "62.1 mi"},
    {100000, "100 km", "62.1 mi"},
    {1234567, "1235 km", "767.1 mi"},
  };
  for (auto &c : cases) {
    fmtDist(b, sizeof(b), c.m);
    CHECK(!strcmp(b, c.metric));
    fmtDistImp(b, sizeof(b), c.m);
    CHECK(!strcmp(b, c.imperial));
  }
}

static void mapPixelsMatchReference() {
  int32_t x, y;
  mapLatLonToPx(0, 0, 0, x, y);
  CHECK(x == 128 && y == 128);                // the middle of the one tile at zoom 0
  mapLatLonToPx(LON_LAT, LON_LON, 13, x, y);
  CHECK(x == 1047831 && y == 697356);
  CHECK(x / 256 == 4093 && y / 256 == 2724);  // the tile file is /maps/13/4093/2724.jpg
  mapLatLonToPx(-33.8688, 151.2093, 10, x, y);  // Sydney: south and east
  CHECK(x == 241179 && y == 157310);
  CHECK(mapWorld(0) == 256.0 && mapWorld(18) == 67108864.0);
}

static void mapPixelsRoundTrip() {
  for (int z = 8; z <= 18; z += 5) {
    int32_t x, y;
    double lat, lon;
    mapLatLonToPx(LON_LAT, LON_LON, z, x, y);
    mapPxToLatLon(x, y, z, lat, lon);
    double pixelDeg = 360.0 / mapWorld(z);    // one pixel of longitude
    CHECK_NEAR(lon, LON_LON, pixelDeg);
    CHECK_NEAR(lat, LON_LAT, pixelDeg);
  }
}

static void mapCenterFile() {
  MapCenter c;
  CHECK(mapParseCenter("51.5074 -0.1278 13 10 16", c));
  CHECK_NEAR(c.lat, 51.5074, 1e-9);
  CHECK_NEAR(c.lon, -0.1278, 1e-9);
  CHECK(c.z == 13 && c.minZ == 10 && c.maxZ == 16);
  CHECK(mapParseCenter("  1.5\t2.5 5 5 5  ", c));
  CHECK(c.z == 5 && c.minZ == 5 && c.maxZ == 5);
  CHECK(!mapParseCenter("", c));
  CHECK(!mapParseCenter("51.5074 -0.1278 13 10", c));           // a value is missing
  CHECK(!mapParseCenter("lat lon 13 10 16", c));
}

static void mapCenterZoomIsForcedIntoRange() {
  MapCenter c;
  CHECK(mapParseCenter("0 0 30 -4 99", c));
  CHECK(c.minZ == 0 && c.maxZ == 18 && c.z == 18);
  CHECK(mapParseCenter("0 0 2 12 9", c));                     // max below min
  CHECK(c.minZ == 12 && c.maxZ == 12 && c.z == 12);
  CHECK(mapParseCenter("0 0 3 6 14", c));                     // start zoom below the range
  CHECK(c.z == 6);
}

// ---------- trip stats ----------

// One sample 0.0001 degrees of latitude north of the last is 11.1 m.
static const double STEP = 0.0001;

static void tripFirstSampleOnlySetsTheStart() {
  TripStats t;
  t.sample(true, 40.0, 10.0, 100, 4.0f, false);
  CHECK(t.have);
  CHECK(t.dist == 0 && t.moveS == 0 && t.maxKmh == 0 && t.climb == 0);
  CHECK(t.spd == 4.0f);
}

static void tripAddsDistanceAndMovingTime() {
  TripStats t;
  t.sample(true, 40.0, 10.0, 100, 5.0f, false);
  for (int i = 1; i <= 10; i++) t.sample(true, 40.0 + STEP * i, 10.0, 100, 5.0f, false);
  CHECK_NEAR(t.dist, 111.19, 0.05);
  CHECK(t.moveS == 10 * TRIP_SAMPLE_S);
  CHECK(t.maxKmh == 5.0f);
}

static void tripIgnoresJitterAndStandingStill() {
  TripStats t;
  t.sample(true, 40.0, 10.0, 100, 0, false);
  for (int i = 0; i < 20; i++) t.sample(true, 40.0 + (i % 2) * 0.00003, 10.0, 100, 0.4f, false);   // 3 m back and forth
  CHECK(t.dist == 0);
  CHECK(t.moveS == 0);                        // under 1.5 km/h does not count as moving
}

static void tripSlowDriftStillAddsUp() {
  // Steps under 5 m are not added one by one, but the start point stays put, so a slow walk is counted
  // once it has gone 5 m.
  TripStats t;
  t.sample(true, 40.0, 10.0, 100, 0, false);
  for (int i = 1; i <= 10; i++) t.sample(true, 40.0 + 0.00001 * i, 10.0, 100, 2.0f, false);   // 1.1 m a step
  CHECK_NEAR(t.dist, 11.12, 0.01);            // counted in two legs of five steps
}

static void tripTopSpeedIgnoresImpossibleValues() {
  TripStats t;
  t.sample(true, 40.0, 10.0, 100, 0, false);
  t.sample(true, 40.0, 10.0, 100, 80.0f, false);
  t.sample(true, 40.0, 10.0, 100, 900.0f, false);   // a GPS glitch
  t.sample(true, 40.0, 10.0, 100, 60.0f, false);
  CHECK(t.maxKmh == 80.0f);
  CHECK(t.spd == 60.0f);
}

static void tripClimbCountsRisesOverThreeMetres() {
  TripStats t;
  t.sample(true, 40.0, 10.0, 100, 0, false);
  t.sample(true, 40.0, 10.0, 102, 0, false);        // noise: under 3 m
  CHECK(t.climb == 0);
  t.sample(true, 40.0, 10.0, 104, 0, false);        // 4 m above the start
  CHECK_NEAR(t.climb, 4.0, 1e-4);
  t.sample(true, 40.0, 10.0, 90, 0, false);         // a descent adds nothing and moves the reference
  CHECK_NEAR(t.climb, 4.0, 1e-4);
  t.sample(true, 40.0, 10.0, 95, 0, false);
  CHECK_NEAR(t.climb, 9.0, 1e-4);
}

static void tripPhoneFixWorksOutSpeedAndSkipsAltitude() {
  TripStats t;
  t.sample(true, 40.0, 10.0, 0, 0, true);
  t.sample(true, 40.0 + STEP, 10.0, 500, 0, true);  // 11.1 m in one sample period
  CHECK_NEAR(t.spd, 11.119 / TRIP_SAMPLE_S * 3.6, 0.01);
  CHECK(t.moveS == TRIP_SAMPLE_S);
  CHECK(t.climb == 0);                                // the phone sends no altitude
}

static void tripLostFixStartsANewLeg() {
  TripStats t;
  t.sample(true, 40.0, 10.0, 100, 5.0f, false);
  t.sample(true, 40.0 + STEP, 10.0, 100, 5.0f, false);
  double before = t.dist;
  t.sample(false, 0, 0, 0, 0, false);
  CHECK(!t.have && t.spd == 0);
  t.sample(true, 41.0, 10.0, 100, 5.0f, false);       // 111 km away when the fix comes back
  CHECK(t.dist == before);                            // the gap is not counted as travel
  t.reset();
  CHECK(t.dist == 0 && t.moveS == 0 && t.maxKmh == 0 && t.climb == 0 && !t.have);
}

static const Test TESTS[] = {
  {"geo: distance matches the reference", distanceMatchesReference},
  {"geo: distance across the date line and the poles", distanceCrossesTheDateLine},
  {"geo: bearing matches the reference", bearingMatchesReference},
  {"geo: compass point names", cardinalNames},
  {"geo: distance text, metric and imperial", distanceText},
  {"map: pixel position matches the reference", mapPixelsMatchReference},
  {"map: pixel position round trip", mapPixelsRoundTrip},
  {"map: center.txt", mapCenterFile},
  {"map: zoom levels are forced into range", mapCenterZoomIsForcedIntoRange},
  {"trip: the first sample only sets the start", tripFirstSampleOnlySetsTheStart},
  {"trip: distance and moving time add up", tripAddsDistanceAndMovingTime},
  {"trip: jitter and standing still are ignored", tripIgnoresJitterAndStandingStill},
  {"trip: a slow walk still adds up", tripSlowDriftStillAddsUp},
  {"trip: top speed ignores impossible values", tripTopSpeedIgnoresImpossibleValues},
  {"trip: climb counts rises over 3 m", tripClimbCountsRisesOverThreeMetres},
  {"trip: a phone fix works out speed, skips altitude", tripPhoneFixWorksOutSpeedAndSkipsAltitude},
  {"trip: a lost fix starts a new leg", tripLostFixStartsANewLeg},
};

int main() { return runTests(TESTS); }
