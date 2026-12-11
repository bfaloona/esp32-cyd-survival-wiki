// Optional GPS (Teyleten ATGM336H or any NMEA module, 9600 baud). Read-only: we only listen.
// Enabled when PIN_GPS_RX >= 0 (see config.h). Tracked in issue #12.
#pragma once
#include <Arduino.h>
#include "nmea.h"   // GpsFix and the sentence parser


void gpsBegin();                     // call once from setup()
void gpsLoop();                      // call from loop(): reads whatever has arrived
bool gpsPresent();                   // compiled in (PIN_GPS_RX >= 0)
GpsFix gpsGet();                     // copy of the latest state
uint32_t gpsFixAgeS();               // seconds since the last fix, 0xFFFFFFFF if none
bool gpsUtcNow(uint32_t *epochS);       // UTC seconds since 1970 from the GPS time stamp, advancing with millis(); false until the GPS has given the time
uint32_t gpsTimeSyncAgeS();           // seconds since the GPS last gave the time, 0xFFFFFFFF if never
void gpsSetPhone(double lat, double lon, float accM);   // a phone shared its position (phone map page); used when no module has a fix