// Host unit tests for firmware/src/reqguard.h: the size limits on one request to the plain web server.
#include "host_check.h"
#include "reqguard.h"
#include <string>

static int feed(ReqGuard &g, const std::string &s) {       // bytes the guard let through
  int n = 0;
  for (char c : s) if (g.take((unsigned char)c)) n++; else break;
  return n;
}

static void anOrdinaryRequestPasses() {
  ReqGuard g;
  std::string req = "POST /api/mesh/send HTTP/1.1\r\nHost: 192.168.4.1\r\nContent-Length: 22\r\n\r\nfrom=Ann&text=hello+there";
  CHECK(feed(g, req) == (int)req.size());
  CHECK(!g.tripped);
  CHECK(g.room(5000) == REQ_MAX_BYTES - req.size());
}

static void aRequestWithManyFieldsIsStopped() {
  // Each '&' makes the web server library reserve one more argument slot: thousands of them use up the memory.
  ReqGuard g;
  std::string req = "GET /?" + std::string(5000, '&');
  CHECK(feed(g, req) == 6 + REQ_MAX_AMPS);
  CHECK(g.tripped);
  CHECK(g.room(100) == 0);
  CHECK(!g.take('a'));                                     // nothing more passes once it has tripped
}

static void aLongRequestIsStopped() {
  ReqGuard g;
  std::string req = "POST /api/mesh/send HTTP/1.1\r\n\r\ntext=" + std::string(100000, 'a');
  CHECK(feed(g, req) == REQ_MAX_BYTES);
  CHECK(g.tripped);
}

static void roomIsNeverMoreThanTheLimitLeaves() {
  ReqGuard g;
  CHECK(g.room(100) == 100);
  CHECK(g.room(1000000) == REQ_MAX_BYTES);
  feed(g, std::string(REQ_MAX_BYTES - 10, 'a'));
  CHECK(g.room(100) == 10);
  CHECK(!g.tripped);
  feed(g, std::string(10, 'a'));
  CHECK(!g.tripped);                                       // exactly at the limit is still fine
  CHECK(g.room(100) == 0);
  CHECK(!g.take('a'));
  CHECK(g.tripped);
}

static const Test TESTS[] = {
  {"request guard: an ordinary request passes", anOrdinaryRequestPasses},
  {"request guard: a request with many fields is stopped", aRequestWithManyFieldsIsStopped},
  {"request guard: a long request is stopped", aLongRequestIsStopped},
  {"request guard: room is never more than the limit leaves", roomIsNeverMoreThanTheLimitLeaves},
};

int main() { return runTests(TESTS); }
