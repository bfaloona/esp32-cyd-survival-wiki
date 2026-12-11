#include "web.h"
#include "config.h"
#include "mesh.h"
#include "meshpage.h"
#include "mappage.h"
#include "httpscert.h"
#include "gps.h"
#include "toolspage.h"
#include "webtext.h"
#include "textparse.h"
#include <esp_https_server.h>
#include <WiFi.h>
#include <WebServer.h>
#include <uri/UriGlob.h>
#include "reqguard.h"
#include <DNSServer.h>
#include <SD.h>
#include <lwip/sockets.h>

// Hands a request that ReqGuard has collected and checked to the web server library. The library reads
// from the buffer only, so it can not wait for, or be surprised by, anything on the network.
class BufClient : public WiFiClient {
  const ReqGuard &req;
  size_t pos = 0;
public:
  BufClient(const WiFiClient &c, const ReqGuard &r) : WiFiClient(c), req(r) { Stream::_timeout = 0; }   // the end of the buffer is the end: no timed wait
  int available() override { return (int)(req.len - pos); }
  int peek() override { return pos < req.len ? (uint8_t)req.buf[pos] : -1; }
  int read() override { return pos < req.len ? (uint8_t)req.buf[pos++] : -1; }
  int read(uint8_t *buf, size_t size) override {
    size_t n = min(size, req.len - pos);
    memcpy(buf, req.buf + pos, n);
    pos += n;
    return n ? (int)n : -1;
  }
};

#define REQ_WAIT_MS 2000     // a whole request must arrive within this time of its first byte

// The plain web server with the request limits of reqguard.h. handleClient() follows the library's own
// loop, with one change: the request is collected and checked first, and the library parses the copy.
class GuardedServer : public WebServer {
  ReqGuard req;
  uint32_t firstByteMs = 0;
  void drop() {
    _currentClient = WiFiClient();
    _currentStatus = HC_NONE;
    _currentUpload.reset();
    _currentRaw.reset();
  }
public:
  using WebServer::WebServer;
  void handleClient() override {
    if (_currentStatus == HC_NONE) {
      _currentClient = _server.available();
      if (!_currentClient) return;
      _currentStatus = HC_WAIT_READ;
      _statusChange = millis();
      req.reset();
    }
    if (!_currentClient.connected() && !_currentClient.available()) { drop(); return; }
    if (req.len == 0) firstByteMs = millis();
    ReqState st = req.state;
    while (st == REQ_MORE && _currentClient.available() > 0) st = req.feed(_currentClient.read());
    if (st == REQ_MORE) {                                  // come back on the next pass: never block here
      uint32_t waited = millis() - (req.len ? firstByteMs : _statusChange);
      if (waited > (req.len ? REQ_WAIT_MS : HTTP_MAX_DATA_WAIT)) drop();
      return;
    }
    if (st == REQ_BAD) {
      _currentClient.print("HTTP/1.1 413 Payload Too Large\r\nConnection: close\r\nContent-Length: 0\r\n\r\n");
    } else {
      BufClient b(_currentClient, req);
      if (_parseRequest(b)) {
        _currentClient.setTimeout(HTTP_MAX_SEND_WAIT / 1000);
        _contentLength = CONTENT_LENGTH_NOT_SET;
        _handleRequest();
      }
    }
    drop();
  }
};

static GuardedServer server(80);
static DNSServer dns;
static TaskHandle_t webTaskHandle = nullptr;
static volatile bool running = false;
static volatile bool stopRequested = false;
static bool routesAdded = false;
static const IPAddress apIP(192, 168, 4, 1);

// Send the visitor to the wiki home page. Phones open this automatically
// when their connectivity check gets redirected (the "captive portal" pop-up).
static void redirectHome() {
  server.sendHeader("Location", String("http://") + apIP.toString() + "/", true);
  server.sendHeader("Cache-Control", "no-cache");
  server.send(302, "text/plain", "");
}

static bool streamPath(const char *path, const char *type, const char *cache) {
  String gz = String(path) + ".gz";
  File f;
  bool zipped = false;
  if (SD.exists(gz)) { f = SD.open(gz, FILE_READ); zipped = true; }
  else if (SD.exists(path)) { f = SD.open(path, FILE_READ); }
  if (!f) return false;
  if (cache) server.sendHeader("Cache-Control", cache);
  if (zipped) server.sendHeader("Content-Encoding", "gzip");
  server.setContentLength(f.size());
  server.send(200, type, "");
  uint8_t buf[2048];
  while (f.available()) {
    size_t n = f.read(buf, sizeof(buf));
    if (!n) break;
    if (server.client().write(buf, n) != n) break;
  }
  f.close();
  return true;
}

static void handleIndex() {
  if (!streamPath(F_WEB_INDEX, "text/html", "no-cache")) {
    server.send(500, "text/html",
                "<h1>Survival Wiki</h1><p>SD card missing or /web/index.html not found.</p>");
  }
}

// /maps/{z}/{x}/{y}.jpg and /maps/center.txt. Nothing else in that folder is served: it also holds the
// board's own GPS track and waypoints.
static void handleMapFile() {
  char path[72];
  if (!webMapPath(server.uri().c_str(), path, sizeof(path)) ||
      !streamPath(path, strstr(path, ".jpg") ? "image/jpeg" : "text/plain", "max-age=86400"))
    server.send(404, "text/plain", "Not found");
}

static void handleStatus() {
  String j = "{\"version\":\"" FW_VERSION "\",\"clients\":";
  j += WiFi.softAPgetStationNum();
  j += ",\"uptime\":";
  j += millis() / 1000;
  j += ",\"sdTotalMB\":";
  j += (uint32_t)(SD.totalBytes() / (1024 * 1024));
  j += ",\"sdUsedMB\":";
  j += (uint32_t)(SD.usedBytes() / (1024 * 1024));
  j += "}";
  server.sendHeader("Cache-Control", "no-cache");
  server.send(200, "application/json", j);
}

// ---- mesh chat for phones ----
static String jsonEsc(const char *s) {
  String o;
  jsonEscTo(o, s);
  return o;
}

static void handleMapPage() {
  server.sendHeader("Cache-Control", "no-cache");
  server.send_P(200, "text/html", MAP_PAGE);
}

static void handleToolsPage() {
  server.sendHeader("Cache-Control", "no-cache");
  server.send_P(200, "text/html", TOOLS_PAGE);
}

static void handleMeshPage() {
  server.sendHeader("Cache-Control", "no-cache");
  server.send_P(200, "text/html", MESH_PAGE);
}

// Messages after `since`, plus who is nearby and who has "heard" our messages. Every list is a snapshot,
// so this is safe to call from the web server task and from the HTTPS server task.
static String buildMeshJson(uint32_t since) {
  MeshMsg msgs[MESH_LOG];
  uint32_t latest = 0;
  int n = meshSnapshot(msgs, MESH_LOG, &latest);
  if (since > latest) since = 0;                       // the board restarted: send everything again
  uint32_t now = millis();
  String j = "{\"name\":\"" + jsonEsc(meshName()) + "\",\"on\":" + (meshActive() ? "1" : "0") +
             ",\"seq\":" + String(latest) + ",\"msgs\":[";
  bool first = true;
  for (int i = 0; i < n; i++) {
    if (msgs[i].seq <= since) continue;
    if (!first) j += ',';
    first = false;
    j += "{\"n\":" + String(msgs[i].seq) + ",\"f\":\"" + jsonEsc(msgs[i].from) + "\",\"t\":\"" +
         jsonEsc(msgs[i].text) + "\",\"a\":" + String((now - msgs[i].ms) / 1000) + "}";
  }
  // "Heard by" for every message this board sent: c = how many boards said they got it, k = the first few names
  j += "],\"acks\":[";
  first = true;
  for (int i = 0; i < n; i++) {
    if (!msgs[i].mine) continue;
    if (!first) j += ',';
    first = false;
    j += "{\"n\":" + String(msgs[i].seq) + ",\"c\":" + String(msgs[i].ackN) + ",\"k\":[";
    for (int k = 0; k < MESH_ACK_NAMES && k < msgs[i].ackN; k++) {
      if (k) j += ',';
      j += "\"" + jsonEsc(msgs[i].ack[k]) + "\"";
    }
    j += "]}";
  }
  j += "],\"peers\":[";
  MeshPeer pl[MESH_PEERS];
  int pn = meshPeerList(pl, MESH_PEERS);
  for (int i = 0; i < pn; i++) {
    if (i) j += ',';
    float d = meshDistanceM(pl[i].rssi);
    j += "{\"n\":\"" + jsonEsc(pl[i].name) + "\",\"r\":" + String((int)pl[i].rssi) + ",\"d\":" +
         String(d < 0 ? -1 : (int)(d + 0.5f)) + "}";
  }
  j += "]}";
  return j;
}

// A message typed on a phone: clean the name, trim the text, and queue it for the mesh.
static bool phoneSend(String from, String text) {
  String name;
  chatNameTo(name, from.c_str(), from.length(), MESH_NAME_LEN - 1);
  name.trim();
  text.trim();
  if (text.length() > CHAT_TEXT_MAX) text = text.substring(0, CHAT_TEXT_MAX);
  return text.length() && meshQueueSend(name.length() ? name.c_str() : "Phone", text.c_str());
}

static void handleMeshApi() {
  server.sendHeader("Cache-Control", "no-cache");
  server.send(200, "application/json", buildMeshJson(server.arg("since").toInt()));
}

static void handleMeshSend() {
  bool ok = phoneSend(server.arg("from"), server.arg("text"));
  server.sendHeader("Cache-Control", "no-cache");
  server.send(200, "application/json", ok ? "{\"ok\":true}" : "{\"ok\":false}");
}

// ---- https (so the phone's browser will share its location) ----
// Browsers only give a page the phone's GPS over https. This second server serves the map and chat pages,
// the same JSON and the map tiles on port 443 with a self-signed certificate.
static httpd_handle_t sslServer = nullptr;

static esp_err_t sslText(httpd_req_t *req, const char *type, const char *body) {
  httpd_resp_set_type(req, type);
  httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
  return httpd_resp_send(req, body, HTTPD_RESP_USE_STRLEN);
}
static esp_err_t sslMapPage(httpd_req_t *req) {
  Serial.printf("[https] map page (heap %u, lowest %u)\n", (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap());
  return sslText(req, "text/html", MAP_PAGE);
}
static esp_err_t sslMeshPage(httpd_req_t *req) { return sslText(req, "text/html", MESH_PAGE); }
static esp_err_t sslToolsPage(httpd_req_t *req) { return sslText(req, "text/html", TOOLS_PAGE); }

static esp_err_t sslRoot(httpd_req_t *req) {           // the wiki itself is on plain http
  httpd_resp_set_status(req, "302 Found");
  httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
  return httpd_resp_send(req, "", 0);
}

static esp_err_t sslMeshApi(httpd_req_t *req) {
  uint32_t since = 0;
  char q[48], v[16];
  if (httpd_req_get_url_query_str(req, q, sizeof(q)) == ESP_OK && httpd_query_key_value(q, "since", v, sizeof(v)) == ESP_OK)
    since = strtoul(v, nullptr, 10);
  return sslText(req, "application/json", buildMeshJson(since).c_str());
}

static String urlDecode(const char *s) {
  String o;
  urlDecodeTo(o, s);
  return o;
}

static esp_err_t sslMeshSend(httpd_req_t *req) {
  char body[256], from[64] = "", text[160] = "";
  int len = req->content_len < sizeof(body) - 1 ? req->content_len : sizeof(body) - 1;
  int r = len > 0 ? httpd_req_recv(req, body, len) : 0;
  if (r > 0) {
    body[r] = 0;
    httpd_query_key_value(body, "from", from, sizeof(from));
    httpd_query_key_value(body, "text", text, sizeof(text));
  }
  bool ok = phoneSend(urlDecode(from), urlDecode(text));
  return sslText(req, "application/json", ok ? "{\"ok\":true}" : "{\"ok\":false}");
}

// The network address of the phone that sent this request. It tells phones apart for the position rule
// (phonegate.h). 1 when the address cannot be read: all phones then count as one, and the board still asks.
static uint32_t sslPeer(httpd_req_t *req) {
  struct sockaddr_in6 a;
  socklen_t len = sizeof(a);
  if (getpeername(httpd_req_to_sockfd(req), (struct sockaddr *)&a, &len) != 0) return 1;
  uint32_t v4 = a.sin6_family == AF_INET6 ? a.sin6_addr.un.u32_addr[3] : ((struct sockaddr_in *)&a)->sin_addr.s_addr;
  return v4 ? v4 : 1;
}

// The phone's map page posts its GPS position here so the board can use it (map, radar, mesh sharing).
// The position is used only after the board's user has allowed this phone on the board's screen.
static esp_err_t sslPos(httpd_req_t *req) {
  char body[96], a[24] = "", b[24] = "", c[12] = "", k[12] = "";
  int len = req->content_len < sizeof(body) - 1 ? req->content_len : sizeof(body) - 1;
  int r = len > 0 ? httpd_req_recv(req, body, len) : 0;
  char reply[80] = "{\"ok\":false}";
  if (r > 0) {
    body[r] = 0;
    bool hasLat = httpd_query_key_value(body, "lat", a, sizeof(a)) == ESP_OK;
    bool hasLon = httpd_query_key_value(body, "lon", b, sizeof(b)) == ESP_OK;
    httpd_query_key_value(body, "acc", c, sizeof(c));
    httpd_query_key_value(body, "key", k, sizeof(k));
    double lat = atof(a), lon = atof(b);
    if (hasLat && hasLon && webPosOk(lat, lon)) {
      uint32_t peer = sslPeer(req);
      uint32_t give = 0;
      PhonePost post = gpsPhonePost(peer, strtoul(k, nullptr, 10), lat, lon, (float)atof(c), &give);
      switch (post) {
        case PHONE_OK:  strcpy(reply, "{\"ok\":true}"); break;
        // The board's screen names the phone by this address, so the phone page shows it too.
        // "key" is not 0 only when the board made a new one: the phone sends it back with each later post.
        case PHONE_ASK: snprintf(reply, sizeof(reply), "{\"ok\":false,\"ask\":\"%s\",\"key\":%lu}", IPAddress(peer).toString().c_str(), (unsigned long)give); break;
        case PHONE_NO:  strcpy(reply, "{\"ok\":false,\"no\":true}"); break;
      }
    }
  }
  return sslText(req, "application/json", reply);
}
// /maps/{z}/{x}/{y}.jpg and /maps/center.txt, streamed from the SD card in small pieces.
static esp_err_t sslMapFile(httpd_req_t *req) {
  char path[72];
  if (!webMapPath(req->uri, path, sizeof(path))) return httpd_resp_send_404(req);
  File f = SD.open(path, FILE_READ);
  if (!f || f.isDirectory()) { Serial.printf("[https] 404 %s\n", path); return httpd_resp_send_404(req); }
  Serial.printf("[https] %s %u bytes (heap %u, lowest %u)\n", path, (unsigned)f.size(), (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap());
  httpd_resp_set_type(req, strstr(path, ".jpg") ? "image/jpeg" : "text/plain");
  httpd_resp_set_hdr(req, "Cache-Control", "max-age=86400");
  uint8_t *buf = (uint8_t *)malloc(2048);
  esp_err_t res = ESP_OK;
  while (buf && f.available()) {
    size_t n = f.read(buf, 2048);
    if (!n) break;
    if (httpd_resp_send_chunk(req, (const char *)buf, n) != ESP_OK) { res = ESP_FAIL; break; }
  }
  if (res == ESP_OK) httpd_resp_send_chunk(req, nullptr, 0);
  free(buf);
  f.close();
  return res;
}

#define HTTPS_MAX_SOCKETS 3
#define HTTPS_SHED_MS 2000                               // no new secure connection for this long after webShedSecure
static volatile uint32_t shedMs = 0;                     // millis() of the last webShedSecure, 0 = never

// Asks the https task to close a connection. The library skips the close of a connection that has had
// no request yet (it reads that as a race), so the connection is first marked as used.
static void sslClose(httpd_handle_t hd, int fd) {
  httpd_sess_update_lru_counter(hd, fd);
  httpd_sess_trigger_close(hd, fd);
}

// Runs in the https task when a secure connection is open (its memory is taken by then). The library
// ignores the result, so a refusal is a close request, which the same task handles next.
static esp_err_t sslOpened(httpd_handle_t hd, int fd) {
  size_t freeBytes = ESP.getFreeHeap();
  uint32_t shed = shedMs;
  bool justShed = shed && millis() - shed < HTTPS_SHED_MS;   // the board asked for the memory: do not take it back at once
  if (justShed || !webHttpsRoom(freeBytes)) {
    Serial.printf("[https] new connection refused: %u bytes free%s\n", (unsigned)freeBytes, justShed ? ", the board needs memory" : "");
    sslClose(hd, fd);
  }
  return ESP_OK;
}

// The board's own work comes first: closes every secure connection and waits a moment for the memory.
// Called when a large allocation on the board failed. Phones connect again by themselves.
void webShedSecure() {
  if (!sslServer) return;
  int fds[HTTPS_MAX_SOCKETS];
  auto open = [&]() { size_t n = HTTPS_MAX_SOCKETS; return httpd_get_client_list(sslServer, &n, fds) == ESP_OK ? n : 0; };
  size_t n = open();
  if (!n) return;
  Serial.printf("[https] closing %u connections to free memory\n", (unsigned)n);
  shedMs = millis() | 1;
  for (size_t i = 0; i < n; i++) sslClose(sslServer, fds[i]);
  for (int i = 0; i < 40 && open(); i++) delay(10);      // the https task does the closing
}

static void sslStart() {
  if (sslServer) return;
  httpd_ssl_config_t cfg = HTTPD_SSL_CONFIG_DEFAULT();
  cfg.cacert_pem = (const uint8_t *)HTTPS_CERT;         // in this version the server's own certificate goes here
  cfg.cacert_len = sizeof(HTTPS_CERT);
  cfg.prvtkey_pem = (const uint8_t *)HTTPS_KEY;
  cfg.prvtkey_len = sizeof(HTTPS_KEY);
  cfg.httpd.max_open_sockets = HTTPS_MAX_SOCKETS;                        // each secure connection costs about 40 KB of memory
  cfg.httpd.lru_purge_enable = true;                     // drop the oldest idle connection when a new one needs room
  cfg.httpd.open_fn = sslOpened;
  cfg.httpd.stack_size = 10240;
  cfg.httpd.uri_match_fn = httpd_uri_match_wildcard;
  cfg.httpd.max_uri_handlers = 12;
  if (httpd_ssl_start(&sslServer, &cfg) != ESP_OK) {
    sslServer = nullptr;
    Serial.printf("[https] could not start (free heap %u)\n", (unsigned)ESP.getFreeHeap());
    return;
  }
  const httpd_uri_t routes[] = {
    {"/", HTTP_GET, sslRoot, nullptr},
    {"/map", HTTP_GET, sslMapPage, nullptr},
    {"/mesh", HTTP_GET, sslMeshPage, nullptr},
    {"/tools", HTTP_GET, sslToolsPage, nullptr},
    {"/api/mesh", HTTP_GET, sslMeshApi, nullptr},
    {"/api/mesh/send", HTTP_POST, sslMeshSend, nullptr},
    {"/api/pos", HTTP_POST, sslPos, nullptr},
    {"/maps/*", HTTP_GET, sslMapFile, nullptr},
  };
  for (const httpd_uri_t &r : routes) httpd_register_uri_handler(sslServer, &r);
  Serial.printf("[https] listening on port 443 (free heap %u)\n", (unsigned)ESP.getFreeHeap());
}

static void sslStop() {
  if (!sslServer) return;
  httpd_ssl_stop(sslServer);
  sslServer = nullptr;
}
static void handleNotFound() {
  // Any request for another host name (google.com, captive.apple.com, ...) goes home.
  String host = server.hostHeader();
  if (host.length() && host != apIP.toString() && host != "survival.wiki") {
    redirectHome();
    return;
  }
  server.send(404, "text/html",
              "<meta name=viewport content='width=device-width'><h2>Not found</h2>"
              "<p><a href='/'>Back to the Survival Wiki</a></p>");
}

static void webTask(void *) {
  while (!stopRequested) {
    dns.processNextRequest();
    server.handleClient();
    vTaskDelay(pdMS_TO_TICKS(2));
  }
  webTaskHandle = nullptr;
  vTaskDelete(nullptr);
}

void webStart(const WifiConfig &cfg) {
  if (running) return;
  WifiPass passKind = wifiPassKind(cfg.password.length());
  if (passKind == WIFI_PASS_SHORT) {                     // the Phone Access screen tells the user
    Serial.println("[wifi] hotspot not started: the password in config.txt has under 8 characters");
    return;
  }
  static bool eventsAdded = false;
  if (!eventsAdded) {
    eventsAdded = true;
    WiFi.onEvent([](WiFiEvent_t e, WiFiEventInfo_t info) {
      if (e == ARDUINO_EVENT_WIFI_AP_STACONNECTED) Serial.println("[wifi] phone connected");
      else if (e == ARDUINO_EVENT_WIFI_AP_STADISCONNECTED) Serial.println("[wifi] phone disconnected");
      else if (e == ARDUINO_EVENT_WIFI_AP_STAIPASSIGNED)
        Serial.printf("[wifi] gave phone address " IPSTR "\n", IP2STR(&info.wifi_ap_staipassigned.ip));
    });
  }
  // Start the hotspot with the chip's defaults (address 192.168.4.1, DHCP on).
  // Setting the address before the AP is up can leave phones without an IP
  // address, which phones report as "unable to join".
  WiFi.persistent(false);
  WiFi.mode(WIFI_AP);
  const char *pass = passKind == WIFI_PASS_SET ? cfg.password.c_str() : nullptr;
  bool ok = WiFi.softAP(cfg.ssid.c_str(), pass, cfg.channel, 0, 4);
  delay(300);
  Serial.printf("[wifi] hotspot '%s' %s, %s, channel %d, address %s\n", cfg.ssid.c_str(),
                ok ? "started" : "FAILED", pass ? "password set" : "open",
                cfg.channel, WiFi.softAPIP().toString().c_str());

  dns.setErrorReplyCode(DNSReplyCode::NoError);
  dns.start(53, "*", apIP);

  if (!routesAdded) {
  routesAdded = true;
  // Connectivity checks used by Android, iOS/macOS and Windows -> portal pop-up
  const char *probes[] = {"/generate_204", "/gen_204", "/hotspot-detect.html",
                          "/library/test/success.html", "/connecttest.txt",
                          "/ncsi.txt", "/redirect", "/success.txt", "/canonical.html",
                          "/fwlink"};
  for (const char *p : probes) server.on(p, redirectHome);

  server.on("/", handleIndex);
  server.on("/index.html", handleIndex);
  server.on("/api/status", handleStatus);
  server.on("/mesh", handleMeshPage);
  server.on("/tools", handleToolsPage);
  server.on("/map", handleMapPage);
  server.on(UriGlob("/maps/*"), HTTP_GET, handleMapFile);
  server.on("/api/mesh", handleMeshApi);
  server.on("/api/mesh/send", HTTP_POST, handleMeshSend);
  server.serveStatic("/web", SD, "/web", "max-age=86400");
  server.serveStatic("/wiki", SD, "/wiki", "max-age=3600");
  server.serveStatic("/library", SD, "/library", "max-age=86400");
  server.onNotFound(handleNotFound);
  }
  server.begin();
  sslStart();

  stopRequested = false;
  running = true;
  xTaskCreatePinnedToCore(webTask, "web", 12288, nullptr, 1, &webTaskHandle, 0);   // room for the chat snapshot
}

void webStop() {
  if (!running) return;
  stopRequested = true;
  for (int i = 0; i < 200 && webTaskHandle; i++) delay(5);
  sslStop();
  server.stop();
  dns.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_OFF);
  gpsPhoneReset();                                       // "Wi-Fi off" is how the board's user takes a phone's permission away
  running = false;
}

bool webRunning() { return running; }
int webClientCount() { return running ? WiFi.softAPgetStationNum() : 0; }
String webIP() { return apIP.toString(); }

static String qrEscape(const String &s) {
  String o;
  qrEscapeTo(o, s.c_str(), s.length());
  return o;
}

String webQRText(const WifiConfig &cfg) {
  if (wifiPassKind(cfg.password.length()) == WIFI_PASS_SET)
    return "WIFI:T:WPA;S:" + qrEscape(cfg.ssid) + ";P:" + qrEscape(cfg.password) + ";;";
  return "WIFI:T:nopass;S:" + qrEscape(cfg.ssid) + ";;";
}
