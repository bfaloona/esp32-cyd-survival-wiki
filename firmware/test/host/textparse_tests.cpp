// Host unit tests for firmware/src/textparse.h: the line parsing behind the catalogs, waypoints and
// config.txt on the SD card (main.cpp).
#include <cstring>
#include <string>
#include <vector>

#include "host_check.h"
#include "textparse.h"

// The fields main.cpp's splitTabs would return for this line.
static std::vector<std::string> fields(const char *line, int maxParts) {
  std::vector<std::string> out;
  int pos = 0;
  TextSpan f;
  while ((int)out.size() < maxParts && tabNext(line, pos, f)) out.push_back(std::string(line + f.start, f.len));
  return out;
}

static void tabsSplitACatalogRow() {
  auto f = fields("cpr\tfirst-aid\tCPR for adults", 3);
  CHECK(f.size() == 3);
  if (f.size() == 3) CHECK(f[0] == "cpr" && f[1] == "first-aid" && f[2] == "CPR for adults");
}

static void tabsTrimEachField() {
  auto f = fields("  water \t  #1E88E5\t Find and clean water  ", 4);
  CHECK(f.size() == 3);
  if (f.size() == 3) CHECK(f[0] == "water" && f[1] == "#1E88E5" && f[2] == "Find and clean water");
}

static void tabsKeepEmptyFields() {
  auto f = fields("a\t\tc\t", 4);
  CHECK(f.size() == 4);
  if (f.size() == 4) CHECK(f[0] == "a" && f[1] == "" && f[2] == "c" && f[3] == "");
  CHECK(fields("", 4).size() == 1);           // an empty line is one empty field
  CHECK(fields("no tabs here", 4).size() == 1);
  CHECK(fields("   ", 4)[0] == "");
}

static void tabsDropFieldsPastTheLimit() {
  auto f = fields("a\tb\tc\td\te", 3);
  CHECK(f.size() == 3);
  if (f.size() == 3) CHECK(f[2] == "c");      // the last field does not swallow the rest of the line
}

static void trimRemovesAllWhiteSpace() {
  const char *s = " \t\r\n x y \v\f ";
  TextSpan t = textTrim(s, {0, (int)strlen(s)});
  CHECK(std::string(s + t.start, t.len) == "x y");
  t = textTrim(s, {0, 4});                    // only white space
  CHECK(t.len == 0);
}

// ---------- config.txt ----------

struct Cfg { std::string ssid = "SurvivalWiki", password = ""; int channel = 6; };

// Applies a line the way loadConfig in main.cpp does.
static CfgKey apply(Cfg &c, const char *line) {
  TextSpan v;
  int channel = 0;
  CfgKey k = cfgParseLine(line, v, channel);
  if (k == CFG_SSID) c.ssid.assign(line + v.start, v.len);
  if (k == CFG_PASSWORD) c.password.assign(line + v.start, v.len);
  if (k == CFG_CHANNEL) c.channel = channel;
  return k;
}

static void configReadsTheThreeSettings() {
  Cfg c;
  CHECK(apply(c, "ssid=Cabin") == CFG_SSID);
  CHECK(apply(c, "password=correct horse") == CFG_PASSWORD);
  CHECK(apply(c, "channel=11") == CFG_CHANNEL);
  CHECK(c.ssid == "Cabin" && c.password == "correct horse" && c.channel == 11);
}

static void configTrimsAroundKeyAndValue() {
  Cfg c;
  CHECK(apply(c, "   ssid  =   My Wiki   ") == CFG_SSID);
  CHECK(c.ssid == "My Wiki");                 // spaces inside the name stay
  CHECK(apply(c, "\tchannel\t=\t3\t") == CFG_CHANNEL);
  CHECK(c.channel == 3);
}

static void configSkipsCommentsBlanksAndUnknownKeys() {
  Cfg c;
  CHECK(apply(c, "") == CFG_NONE);
  CHECK(apply(c, "    ") == CFG_NONE);
  CHECK(apply(c, "# ssid=Commented") == CFG_NONE);
  CHECK(apply(c, "   # channel=1") == CFG_NONE);
  CHECK(apply(c, "ssid") == CFG_NONE);        // no '='
  CHECK(apply(c, "colour=blue") == CFG_NONE);
  CHECK(apply(c, "SSID=Shout") == CFG_NONE);  // keys are lower case only
  CHECK(apply(c, "ssidx=Longer") == CFG_NONE);
  CHECK(apply(c, "ssi=Shorter") == CFG_NONE);
  CHECK(apply(c, "=value") == CFG_NONE);
  CHECK(c.ssid == "SurvivalWiki" && c.password == "" && c.channel == 6);
}

static void configSplitsAtTheFirstEquals() {
  Cfg c;
  CHECK(apply(c, "password=a=b==c") == CFG_PASSWORD);
  CHECK(c.password == "a=b==c");
  CHECK(apply(c, "password=#not a comment") == CFG_PASSWORD);
  CHECK(c.password == "#not a comment");
}

static void configEmptyNameIsIgnoredButEmptyPasswordIsNot() {
  Cfg c;
  c.password = "old password";
  CHECK(apply(c, "ssid=") == CFG_NONE);
  CHECK(apply(c, "ssid=    ") == CFG_NONE);
  CHECK(c.ssid == "SurvivalWiki");
  CHECK(apply(c, "password=") == CFG_PASSWORD);   // an empty password means an open network
  CHECK(c.password == "");
}

static void configReadsTheMeshKey() {
  TextSpan v;
  int channel = 0;
  const char *line = " meshkey = blue heron 42 ";
  CHECK(cfgParseLine(line, v, channel) == CFG_MESHKEY);
  CHECK(std::string(line + v.start, v.len) == "blue heron 42");
  CHECK(cfgParseLine("meshkey=", v, channel) == CFG_MESHKEY);   // empty: no group key
  CHECK(v.len == 0);
  std::string longKey = "meshkey=" + std::string(100, 'k');
  CHECK(cfgParseLine(longKey.c_str(), v, channel) == CFG_MESHKEY);
  CHECK(v.len == CFG_MESHKEY_MAX);
  CHECK(cfgParseLine("meshkeys=abcdefgh", v, channel) == CFG_NONE);
  // Capitals in the name: a key the user typed must not be dropped without a word.
  CHECK(cfgParseLine("Meshkey=blue heron 42", v, channel) == CFG_MESHKEY);
  CHECK(cfgParseLine("MESHKEY=blue heron 42", v, channel) == CFG_MESHKEY);
  CHECK(cfgParseLine("Password=correct horse", v, channel) == CFG_PASSWORD);
}

static void aShortPasswordIsNotAnOpenNetwork() {
  CHECK(wifiPassKind(0) == WIFI_PASS_OPEN);       // "password=" is the documented way to ask for an open network
  CHECK(wifiPassKind(1) == WIFI_PASS_SHORT);
  CHECK(wifiPassKind(7) == WIFI_PASS_SHORT);
  CHECK(wifiPassKind(8) == WIFI_PASS_SET);
  CHECK(wifiPassKind(CFG_PASSWORD_MAX) == WIFI_PASS_SET);
}

static void configCutsLongValues() {
  Cfg c;
  std::string name(40, 'n'), pass(80, 'p');
  CHECK(apply(c, ("ssid=" + name).c_str()) == CFG_SSID);
  CHECK(apply(c, ("password=" + pass).c_str()) == CFG_PASSWORD);
  CHECK(c.ssid == std::string(31, 'n'));
  CHECK(c.password == std::string(63, 'p'));   // the longest WPA2 passphrase
  CHECK(CFG_SSID_MAX == 31 && CFG_PASSWORD_MAX == 63);
  name.resize(31); pass.resize(63);
  CHECK(apply(c, ("ssid=" + name).c_str()) == CFG_SSID && c.ssid.size() == 31);
  CHECK(apply(c, ("password=" + pass).c_str()) == CFG_PASSWORD && c.password.size() == 63);
}

static void configChannelMustBeOneToEleven() {
  Cfg c;
  const char *bad[] = {"channel=0", "channel=12", "channel=-3", "channel=", "channel=six", "channel=99999999999"};
  for (const char *line : bad) CHECK(apply(c, line) == CFG_NONE);
  CHECK(c.channel == 6);
  CHECK(apply(c, "channel=1") == CFG_CHANNEL && c.channel == 1);
  CHECK(apply(c, "channel= 11 ") == CFG_CHANNEL && c.channel == 11);
  CHECK(apply(c, "channel=7 (quiet here)") == CFG_CHANNEL && c.channel == 7);   // text after the number is ignored
}

static void hexColors() {
  uint8_t r = 0, g = 0, b = 0;
  CHECK(hexRgb("#1E88E5", r, g, b) && r == 0x1E && g == 0x88 && b == 0xE5);
  CHECK(hexRgb("#ffffff", r, g, b) && r == 255 && g == 255 && b == 255);
  CHECK(hexRgb("#000000", r, g, b) && r == 0 && g == 0 && b == 0);
  CHECK(!hexRgb("", r, g, b));
  CHECK(!hexRgb("#FFF", r, g, b));            // the short form is not supported
  CHECK(!hexRgb("1E88E5F", r, g, b));         // no '#'
  CHECK(hexRgb("#zzzzzz", r, g, b) && r == 0 && g == 0 && b == 0);   // not hex: reads as black
}

static const Test TESTS[] = {
  {"tabs: a catalog row splits into its fields", tabsSplitACatalogRow},
  {"tabs: each field is trimmed", tabsTrimEachField},
  {"tabs: empty fields are kept", tabsKeepEmptyFields},
  {"tabs: fields past the limit are dropped", tabsDropFieldsPastTheLimit},
  {"trim: all white space goes", trimRemovesAllWhiteSpace},
  {"config: ssid, password and channel", configReadsTheThreeSettings},
  {"config: spaces round key and value", configTrimsAroundKeyAndValue},
  {"config: comments, blanks and unknown keys", configSkipsCommentsBlanksAndUnknownKeys},
  {"config: split at the first '='", configSplitsAtTheFirstEquals},
  {"config: empty name ignored, empty password accepted", configEmptyNameIsIgnoredButEmptyPasswordIsNot},
  {"config: the mesh group key", configReadsTheMeshKey},
  {"config: a password of 1 to 7 characters is not an open network", aShortPasswordIsNotAnOpenNetwork},
  {"config: name cut to 31 bytes, password to 63", configCutsLongValues},
  {"config: channel must be 1 to 11", configChannelMustBeOneToEleven},
  {"colors: #rrggbb", hexColors},
};

int main() { return runTests(TESTS); }
