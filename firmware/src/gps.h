// Optional GPS (Teyleten ATGM336H or any NMEA module, 9600 baud). Read-only: we only listen.
// Enabled when PIN_GPS_RX >= 0 (see config.h). Tracked in issue #12.
#pragma once
#include <Arduino.h>
#include "nmea.h"   // GpsFix and the sentence parser
#include "phonegate.h"   // PhonePost


void gpsBegin();                     // call once from setup()
void gpsLoop();                      // call from loop(): reads whatever has arrived
bool gpsPresent();                   // compiled in (PIN_GPS_RX >= 0)
GpsFix gpsGet();                     // copy of the latest state
uint32_t gpsFixAgeS();               // seconds since the last fix, 0xFFFFFFFF if none
bool gpsUtcNow(uint32_t *epochS);       // UTC seconds since 1970 from the GPS time stamp, advancing with millis(); false until the GPS has given the time
uint32_t gpsTimeSyncAgeS();           // seconds since the GPS last gave the time, 0xFFFFFFFF if never
// A phone at network address `addr` posted its position (phone map page). The position is used, when no
// module has a fix, only if the board's user has allowed that phone (see phonegate.h). Safe to call from the
// web server tasks.
// `key` is the key the phone holds (0 = none). *give is set to the key the phone must send from now on, or 0.
PhonePost gpsPhonePost(uint32_t addr, uint32_t key, double lat, double lon, float accM, uint32_t *give);
uint32_t gpsPhoneAsking(uint32_t *code);   // the phone the board should ask its user about (0 = none), and the code to show
void gpsPhoneAnswer(uint32_t addr, bool allow, uint32_t shownCode);   // the user's answer for the phone and code the screen showed
void gpsPhoneReset();                // forget the allowed phone and its position (the hotspot was turned off)