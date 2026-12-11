#include "gps.h"
#include "config.h"

// ---- a position sent by the phone's browser (web.cpp, /api/pos). Used when no GPS module has a fix. ----
static struct { double lat, lon; float acc; uint32_t ms; } phoneFix = {};
static portMUX_TYPE phoneMux = portMUX_INITIALIZER_UNLOCKED;

static PhoneGate phoneGate;                          // guarded by phoneMux

PhonePost gpsPhonePost(uint32_t addr, uint32_t key, double lat, double lon, float accM, uint32_t *give) {
  uint32_t fresh = esp_random();                     // outside the lock: it may wait for the random source
  portENTER_CRITICAL(&phoneMux);
  uint32_t now = millis();
  PhonePost r = phoneGate.post(addr, key, now, fresh, give);
  if (r == PHONE_OK) {
    phoneFix.lat = lat; phoneFix.lon = lon; phoneFix.acc = accM;
    phoneFix.ms = now | 1;                           // never 0, 0 means "never"
  }
  portEXIT_CRITICAL(&phoneMux);
  return r;
}

uint32_t gpsPhoneAsking(uint32_t *code) {
  portENTER_CRITICAL(&phoneMux);
  uint32_t a = phoneGate.asking(millis());
  *code = phoneGate.code();
  portEXIT_CRITICAL(&phoneMux);
  return a;
}

void gpsPhoneReset() {
  portENTER_CRITICAL(&phoneMux);
  phoneGate.reset();
  phoneFix.ms = 0;
  portEXIT_CRITICAL(&phoneMux);
}

void gpsPhoneAnswer(uint32_t addr, bool allow, uint32_t shownCode) {
  portENTER_CRITICAL(&phoneMux);
  phoneGate.answer(addr, allow, millis(), shownCode);
  portEXIT_CRITICAL(&phoneMux);
}

static bool phoneFresh(GpsFix *out) {
  portENTER_CRITICAL(&phoneMux);
  double lat = phoneFix.lat, lon = phoneFix.lon;
  uint32_t ms = phoneFix.ms;
  portEXIT_CRITICAL(&phoneMux);
  if (!gpsPhoneFresh(ms, millis())) return false;
  if (out) { out->valid = true; out->lat = lat; out->lon = lon; out->phone = true; out->fixMs = ms; }
  return true;
}

static GpsTime gpsTime = {};

bool gpsUtcNow(uint32_t *epochS) {
  if (!gpsTime.seen) return false;
  if (epochS) *epochS = gpsEpochNow(gpsTime, millis());
  return true;
}
uint32_t gpsTimeSyncAgeS() { return gpsTime.seen ? (millis() - gpsTime.syncMs) / 1000 : 0xFFFFFFFF; }
#if PIN_GPS_RX >= 0
static GpsFix fix = {};
static NmeaLine nmeaIn = {};

void gpsBegin() {
  // TX pin is a spare pin that stays unconnected: -1 would fall back to GPIO 17, which is the blue LED on the 2.8".
  Serial2.begin(9600, SERIAL_8N1, PIN_GPS_RX, PIN_GPS_TX);
}

void gpsLoop() {
  while (Serial2.available()) {
    if (nmeaAdd(nmeaIn, Serial2.read())) nmeaEndOfLine(nmeaIn, fix, gpsTime, millis());
  }
  if (gpsFixStale(fix, millis())) fix.valid = false;
}

bool gpsPresent() { return true; }
GpsFix gpsGet() {
  GpsFix f = fix;
  if (f.valid) return f;                              // the module has a fix: it wins
  GpsFix p = f;
  if (phoneFresh(&p)) return p;                       // otherwise use the phone's position
  return f;
}
uint32_t gpsFixAgeS() {
  GpsFix g = gpsGet();
  return g.fixMs ? (millis() - g.fixMs) / 1000 : 0xFFFFFFFF;
}
#else
void gpsBegin() {}
void gpsLoop() {}
bool gpsPresent() { return phoneFresh(nullptr); }
GpsFix gpsGet() { GpsFix g{}; phoneFresh(&g); g.sentences = g.valid ? 1 : 0; return g; }
uint32_t gpsFixAgeS() {
  GpsFix g = gpsGet();
  return g.fixMs ? (millis() - g.fixMs) / 1000 : 0xFFFFFFFF;
}
#endif