// Wi-Fi hotspot + captive portal + web server (runs in its own task on core 0)
#pragma once
#include <Arduino.h>

struct WifiConfig {
  String ssid = "SurvivalWiki";
  String password = "";      // empty = open network; otherwise 8+ characters (1 to 7: the hotspot does not start)
  uint8_t channel = 6;
};

void webStart(const WifiConfig &cfg);      // does nothing when the password is too short (see wifiPassKind)
void webStop();
void webShedSecure();                      // closes the secure connections to give their memory back to the board
bool webRunning();
int  webClientCount();
String webIP();
String webQRText(const WifiConfig &cfg);   // "WIFI:..." string for the join QR code
