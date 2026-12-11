// Host unit tests for firmware/src/webtext.h: the text rules behind the phone pages (web.cpp).
#include <cstring>
#include <string>

#include "host_check.h"
#include "meshcore.h"
#include "webtext.h"

static std::string jsonEsc(const char *s) { std::string o; jsonEscTo(o, s); return o; }
static std::string urlDecode(const char *s) { std::string o; urlDecodeTo(o, s); return o; }
static std::string qrEscape(const std::string &s) { std::string o; qrEscapeTo(o, s.data(), s.size()); return o; }
static std::string chatName(const std::string &s, size_t max = MESH_NAME_LEN - 1) { std::string o; chatNameTo(o, s.data(), s.size(), max); return o; }

static void jsonEscapesQuotesAndBackslashes() {
  CHECK(jsonEsc("plain text") == "plain text");
  CHECK(jsonEsc("say \"hi\"") == "say \\\"hi\\\"");
  CHECK(jsonEsc("C:\\maps") == "C:\\\\maps");
  CHECK(jsonEsc("\\\"") == "\\\\\\\"");
  CHECK(jsonEsc("") == "");
}

static void jsonDropsControlCharacters() {
  // A raw newline or tab inside a JSON string makes the whole reply unreadable to the phone.
  CHECK(jsonEsc("line1\nline2\ttab\r\x01\x1F") == "line1line2tab");
  CHECK(jsonEsc("caf\xC3\xA9 \x7F") == "caf\xC3\xA9 \x7F");   // bytes from 32 up pass through
}

static void urlDecodeUndoesFormEncoding() {
  CHECK(urlDecode("Need+help+now") == "Need help now");
  CHECK(urlDecode("50%25+done%21") == "50% done!");
  CHECK(urlDecode("a%2Bb%3dc") == "a+b=c");                    // upper and lower case hex
  CHECK(urlDecode("%E0%B8%81") == "\xE0\xB8\x81");
  CHECK(urlDecode("") == "");
}

static void urlDecodeLeavesBrokenEscapes() {
  CHECK(urlDecode("100%") == "100%");                           // '%' at the very end: nothing past it is read
  CHECK(urlDecode("100%4") == "100%4");
  CHECK(urlDecode("%zz%4g") == "%zz%4g");
  CHECK(urlDecode("%%41") == "%A");
}

static void qrEscapesTheWifiSeparators() {
  CHECK(qrEscape("SurvivalWiki") == "SurvivalWiki");
  CHECK(qrEscape("Cabin; North, Wing: \"A\"\\1") == "Cabin\\; North\\, Wing\\: \\\"A\\\"\\\\1");
  CHECK(qrEscape("") == "");
  CHECK(qrEscape(std::string("a\0;b", 4)) == std::string("a\0\\;b", 5));   // a zero byte does not end the text
}

static void chatNameKeepsSafeCharacters() {
  CHECK(chatName("Jim") == "Jim");
  CHECK(chatName("Base_Camp-2.") == "Base_Camp-2");            // the 12th character does not fit
  CHECK(chatName("<b>Jim</b>") == "bJimb");
  CHECK(chatName("J\"i\\m\n") == "Jim");
  CHECK(chatName("\xE0\xB8\x81Sam") == "Sam");                 // letters outside ASCII are dropped
  CHECK(chatName("") == "");
  CHECK(chatName("!!!") == "");
  CHECK(chatName(std::string("A\0B", 3)) == "AB");            // a decoded %00 is dropped, the rest is kept
}

static void chatNameStopsAtTheLimit() {
  CHECK(chatName("abcdefghijklmnopqrstuvwxyz") == "abcdefghijk");
  CHECK(chatName("a!b!c!d!e!f!g!h!i!j!k!l!m") == "abcdefghijk");   // the limit counts kept characters
  CHECK(chatName("abc", 0) == "");
  std::string name = "Jim";                                    // text already in the name counts toward the limit
  chatNameTo(name, " Smith and Sons", 15, 8);
  CHECK(name == "Jim Smit");
}

static void mapPathAcceptsTilesAndTheCenterFile() {
  char path[72];
  CHECK(webMapPath("/maps/13/1312/2860.jpg", path, sizeof(path)));
  CHECK_STR(path, "/maps/13/1312/2860.jpg");
  CHECK(webMapPath("/maps/center.txt?t=123", path, sizeof(path)));
  CHECK_STR(path, "/maps/center.txt");                    // the query string is not part of the file name
  CHECK(webMapPath("/maps/0/0/0.jpg", path, sizeof(path)));
  CHECK(webMapPath("/maps/18/262143/262143.jpg?r=2", path, sizeof(path)));   // the phone map adds ?r= on a retry
  CHECK_STR(path, "/maps/18/262143/262143.jpg");
}

// The maps folder also holds the board's own GPS track and waypoints. A phone on the hotspot must not be
// able to read them, under any spelling that the FAT file system would open as the same file.
static void mapPathRefusesTheTrackAndWaypoints() {
  char path[72];
  CHECK(!webMapPath("/maps/track.csv", path, sizeof(path)));
  CHECK(!webMapPath("/maps/waypoints.txt", path, sizeof(path)));
  CHECK(!webMapPath("/maps/TRACK.CSV", path, sizeof(path)));        // FAT names ignore case
  CHECK(!webMapPath("/maps/track.csv.", path, sizeof(path)));       // FAT drops a dot or space at the end
  CHECK(!webMapPath("/maps/track.csv ", path, sizeof(path)));
  CHECK(!webMapPath("/maps/WAYPOI~1.TXT", path, sizeof(path)));     // the short 8.3 name of waypoints.txt
  CHECK(!webMapPath("/maps/track.csv?x=1.jpg", path, sizeof(path)));
  CHECK(!webMapPath("/maps/13/track.csv", path, sizeof(path)));
}

static void mapPathRefusesEveryOtherName() {
  char path[72];
  CHECK(!webMapPath("/maps/", path, sizeof(path)));
  CHECK(!webMapPath("/maps/13", path, sizeof(path)));
  CHECK(!webMapPath("/maps/13/1312", path, sizeof(path)));
  CHECK(!webMapPath("/maps/a.jpg", path, sizeof(path)));
  CHECK(!webMapPath("/maps/13/1312/a.jpg", path, sizeof(path)));
  CHECK(!webMapPath("/maps/13/1312/.jpg", path, sizeof(path)));
  CHECK(!webMapPath("/maps/13//2860.jpg", path, sizeof(path)));
  CHECK(!webMapPath("/maps/13/1312/2860.jpgx", path, sizeof(path)));
  CHECK(!webMapPath("/maps/13/1312/2860.jpg/", path, sizeof(path)));
  CHECK(!webMapPath("/maps/13/1312/2860", path, sizeof(path)));
  CHECK(!webMapPath("/maps/13/1312/28 60.jpg", path, sizeof(path)));
  CHECK(!webMapPath("/maps/-1/1312/2860.jpg", path, sizeof(path)));
  CHECK(!webMapPath("/maps/1/2/3/4.jpg", path, sizeof(path)));
  CHECK(!webMapPath("/maps/center.txt.", path, sizeof(path)));
  CHECK(!webMapPath("/maps/center.txt/x", path, sizeof(path)));
  CHECK(!webMapPath("/maps/13/1312/12345678.jpg", path, sizeof(path)));   // no zoom level has tile numbers this long
}

static void mapPathRejectsOtherFolders() {
  char path[72];
  CHECK(!webMapPath("/config.txt", path, sizeof(path)));
  CHECK(!webMapPath("/wiki/catalog.tsv", path, sizeof(path)));
  CHECK(!webMapPath("/maps", path, sizeof(path)));
  CHECK(!webMapPath("/mapsX/1.jpg", path, sizeof(path)));
  CHECK(!webMapPath("maps/1.jpg", path, sizeof(path)));
  CHECK(!webMapPath("", path, sizeof(path)));
  CHECK(!webMapPath("?/maps/", path, sizeof(path)));
}

static void mapPathRejectsClimbingOut() {
  char path[72];
  CHECK(!webMapPath("/maps/../config.txt", path, sizeof(path)));
  CHECK(!webMapPath("/maps/13/../../config.txt", path, sizeof(path)));
  CHECK(!webMapPath("/maps/..", path, sizeof(path)));
  CHECK(webMapPath("/maps/1/2/3.jpg?x=..", path, sizeof(path)));   // ".." in the query is cut off before the check
  CHECK_STR(path, "/maps/1/2/3.jpg");
}

static void mapPathRejectsWhatDoesNotFit() {
  char path[16];
  CHECK(webMapPath("/maps/1/2/3.jpg", path, sizeof(path)));    // 15 characters: just fits
  CHECK(!webMapPath("/maps/1/22/3.jpg", path, sizeof(path)));  // 16: a cut name could point at another file
  CHECK(!webMapPath("/maps/1/2/3.jpg?query", path, sizeof(path)));   // the whole request has to fit, query included
  char big[300];
  memset(big, 'a', sizeof(big) - 1);
  memcpy(big, "/maps/", 6);
  big[sizeof(big) - 1] = 0;
  CHECK(!webMapPath(big, path, sizeof(path)));
  CHECK(strlen(path) < sizeof(path));                          // and the buffer is still a valid string
}

static void positionMustBeOnTheGlobe() {
  CHECK(webPosOk(51.5, -0.1));
  CHECK(webPosOk(-90, 180) && webPosOk(90, -180));
  CHECK(webPosOk(0, 10) && webPosOk(10, 0));                   // on the equator or the prime meridian is fine
  CHECK(!webPosOk(0, 0));                                      // what a browser sends when it has no position
  CHECK(!webPosOk(90.01, 0) && !webPosOk(-90.01, 0));
  CHECK(!webPosOk(0, 180.01) && !webPosOk(0, -180.01));
  CHECK(!webPosOk(NAN, 10) && !webPosOk(10, NAN));
}

static void aSecureConnectionIsKeptOnlyWithMemoryToSpare() {
  CHECK(webHttpsRoom(HTTPS_KEEP_FREE));
  CHECK(!webHttpsRoom(HTTPS_KEEP_FREE - 1));
  CHECK(!webHttpsRoom(0));
  CHECK(HTTPS_KEEP_FREE <= 32768);            // a floor above this risks the secure pages on a board with little free memory
}

static const Test TESTS[] = {
  {"json: quotes and backslashes are escaped", jsonEscapesQuotesAndBackslashes},
  {"json: control characters are dropped", jsonDropsControlCharacters},
  {"url: form encoding is undone", urlDecodeUndoesFormEncoding},
  {"url: broken escapes are left as they are", urlDecodeLeavesBrokenEscapes},
  {"qr: Wi-Fi separators are escaped", qrEscapesTheWifiSeparators},
  {"chat name: only safe characters are kept", chatNameKeepsSafeCharacters},
  {"chat name: stops at the limit", chatNameStopsAtTheLimit},
  {"map path: tiles and center.txt are accepted", mapPathAcceptsTilesAndTheCenterFile},
  {"map path: the board's track and waypoints are refused", mapPathRefusesTheTrackAndWaypoints},
  {"map path: every name that is not a tile or center.txt is refused", mapPathRefusesEveryOtherName},
  {"map path: other folders are rejected", mapPathRejectsOtherFolders},
  {"map path: '..' is rejected", mapPathRejectsClimbingOut},
  {"map path: a request too long for the buffer is rejected", mapPathRejectsWhatDoesNotFit},
  {"position: must be on the globe and not 0,0", positionMustBeOnTheGlobe},
  {"web: a secure connection is kept only with memory to spare", aSecureConnectionIsKeptOnlyWithMemoryToSpare},
};

int main() { return runTests(TESTS); }
