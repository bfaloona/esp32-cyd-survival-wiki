// Distance, bearing, map tile and trip maths with no Arduino or board code, so it also builds for the
// host tests (firmware/test/host).
#pragma once
#include <math.h>
#include <stdint.h>
#include <stdio.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

inline double geoDistM(double la1, double lo1, double la2, double lo2) {
  const double R = 6371000.0, d2r = 0.017453292519943295;
  double dla = (la2 - la1) * d2r, dlo = (lo2 - lo1) * d2r;
  double a = sin(dla / 2) * sin(dla / 2) + cos(la1 * d2r) * cos(la2 * d2r) * sin(dlo / 2) * sin(dlo / 2);
  return 2 * R * atan2(sqrt(a), sqrt(1 - a));
}

inline double geoBearing(double la1, double lo1, double la2, double lo2) {   // degrees clockwise from north
  const double d2r = 0.017453292519943295;
  double dlo = (lo2 - lo1) * d2r;
  double y = sin(dlo) * cos(la2 * d2r);
  double x = cos(la1 * d2r) * sin(la2 * d2r) - sin(la1 * d2r) * cos(la2 * d2r) * cos(dlo);
  double b = atan2(y, x) / d2r;
  return b < 0 ? b + 360 : b;
}

inline const char *cardinal(double deg) {
  static const char *D[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  return D[((int)((deg + 22.5) / 45.0)) & 7];
}

#define GEO_TEXT_LEN 24   // room for every text the functions below write

inline void fmtDistTo(char *b, size_t cap, double m) {
  if (m < 1000) snprintf(b, cap, "%d m", (int)(m + 0.5));
  else if (m < 100000) snprintf(b, cap, "%.1f km", m / 1000.0);
  else snprintf(b, cap, "%d km", (int)(m / 1000.0 + 0.5));
}

inline void fmtDistImpTo(char *b, size_t cap, double m) {
  double ft = m * 3.28084;
  if (ft < 1000) snprintf(b, cap, "%d ft", (int)(ft + 0.5));
  else snprintf(b, cap, "%.1f mi", m / 1609.344);
}

// ---- map tiles: the standard "slippy map" layout, 256 pixel tiles ----
inline double mapWorld(int z) { return 256.0 * (double)(1UL << z); }

inline void mapLatLonToPx(double lat, double lon, int z, int32_t &px, int32_t &py) {
  double n = mapWorld(z), r = lat * M_PI / 180.0;
  px = (int32_t)((lon + 180.0) / 360.0 * n);
  py = (int32_t)((1.0 - log(tan(r) + 1.0 / cos(r)) / M_PI) / 2.0 * n);
}

inline void mapPxToLatLon(int32_t px, int32_t py, int z, double &lat, double &lon) {
  double n = mapWorld(z);
  lon = px / n * 360.0 - 180.0;
  lat = atan(sinh(M_PI * (1.0 - 2.0 * py / n))) * 180.0 / M_PI;
}

// /maps/center.txt holds: lat lon startZoom minZoom maxZoom. The zoom levels are forced into 0..18 and into order.
struct MapCenter { double lat, lon; int z, minZ, maxZ; };
inline int geoClamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
inline bool mapParseCenter(const char *line, MapCenter &c) {
  int z, zmin, zmax;
  if (sscanf(line, "%lf %lf %d %d %d", &c.lat, &c.lon, &z, &zmin, &zmax) != 5) return false;
  c.minZ = geoClamp(zmin, 0, 18);
  c.maxZ = geoClamp(zmax, c.minZ, 18);
  c.z = geoClamp(z, c.minZ, c.maxZ);
  return true;
}

// ---- trip stats: one sample every TRIP_SAMPLE_S seconds while the GPS has a fix ----
#define TRIP_SAMPLE_S 2

struct TripStats {
  double dist = 0, lat = 0, lon = 0;     // metres travelled, and the point the next leg is measured from
  uint32_t moveS = 0;                    // seconds spent moving
  float maxKmh = 0, climb = 0, altRef = 0, spd = 0;
  bool have = false;                     // lat, lon and altRef hold a starting point

  void reset() { dist = 0; moveS = 0; maxKmh = 0; climb = 0; have = false; }

  // `phone` marks a position from the phone browser, which has no speed and no altitude of its own.
  void sample(bool valid, double fixLat, double fixLon, float altM, float speedKmh, bool phone) {
    if (!valid) { have = false; spd = 0; return; }
    if (!have) { lat = fixLat; lon = fixLon; altRef = altM; have = true; spd = speedKmh; return; }
    double d = geoDistM(lat, lon, fixLat, fixLon);
    float s = speedKmh;
    if (phone) s = (float)(d / (double)TRIP_SAMPLE_S * 3.6);   // a phone fix has no speed of its own: work it out from the move
    spd = s;
    if (s >= 1.5f) moveS += TRIP_SAMPLE_S;
    if (s > maxKmh && s < 250.0f) maxKmh = s;
    if (d >= 5.0) {                                    // ignore GPS jitter smaller than 5 m
      dist += d; lat = fixLat; lon = fixLon;
    }
    if (!phone) {                                      // climb: only count rises of more than 3 m (altitude is noisy)
      if (altM > altRef + 3.0f) { climb += altM - altRef; altRef = altM; }
      else if (altM < altRef - 3.0f) altRef = altM;
    }
  }
};
