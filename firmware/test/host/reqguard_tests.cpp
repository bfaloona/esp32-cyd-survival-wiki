// Host unit tests for firmware/src/reqguard.h: one whole request to the plain web server is collected and
// checked before the web server library sees any of it.
#include "host_check.h"
#include "reqguard.h"
#include <string>

static ReqGuard g;                                          // 4 KB: not on the test's stack

static ReqState feed(const std::string &s) {
  g.reset();
  ReqState st = REQ_MORE;
  for (char c : s) { st = g.feed((unsigned char)c); if (st != REQ_MORE) break; }
  return st;
}

static const std::string HEAD = "POST /api/mesh/send HTTP/1.1\r\nHost: 192.168.4.1\r\nContent-Type: application/x-www-form-urlencoded\r\n";

static void anOrdinaryGetIsReadyAtTheEndOfItsHeaders() {
  std::string req = "GET /api/mesh?since=4 HTTP/1.1\r\nHost: 192.168.4.1\r\nAccept: */*\r\n\r\n";
  CHECK(feed(req) == REQ_READY);
  CHECK(g.len == req.size());
  CHECK(feed(req.substr(0, req.size() - 1)) == REQ_MORE);  // not ready one byte early
}

static void aPostIsReadyWhenItsWholeBodyIsThere() {
  std::string body = "from=Ann&text=hello+there";
  std::string req = HEAD + "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
  CHECK(feed(req.substr(0, req.size() - 1)) == REQ_MORE);
  CHECK(feed(req) == REQ_READY);
  CHECK(g.len == req.size());
  CHECK(feed(HEAD + "content-length:   25  \r\n\r\n" + body) == REQ_READY);   // the library ignores case and spaces too
}

static void aRequestWithManyFieldsIsRefused() {
  // Each '&' makes the web server library reserve one more argument slot: thousands of them use up the memory.
  CHECK(feed("GET /?" + std::string(REQ_MAX_AMPS, '&') + " HTTP/1.1\r\n\r\n") == REQ_READY);
  CHECK(feed("GET /?" + std::string(REQ_MAX_AMPS + 1, '&') + " HTTP/1.1\r\n\r\n") == REQ_BAD);
  std::string body(REQ_MAX_AMPS + 1, '&');
  CHECK(feed(HEAD + "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body) == REQ_BAD);
}

static void aRequestThatDoesNotFitIsRefused() {
  CHECK(feed("GET /" + std::string(REQ_MAX_BYTES, 'a') + " HTTP/1.1\r\n\r\n") == REQ_BAD);
  // A body that would not fit is refused at the header, before any of it is read: no wait for bytes.
  CHECK(feed(HEAD + "Content-Length: 100000\r\n\r\n") == REQ_BAD);
  CHECK(feed(HEAD + "Content-Length: 99999999999999999999\r\n\r\n") == REQ_BAD);
  // 2^64 + 5 and 2^32 + 5: a length that wraps round to 5 in the number type must not pass as 5.
  CHECK(feed(HEAD + "Content-Length: 18446744073709551621\r\n\r\nhello") == REQ_BAD);
  CHECK(feed(HEAD + "Content-Length: 4294967301\r\n\r\nhello") == REQ_BAD);
  std::string head = HEAD + "Content-Length: 3000\r\n\r\n";
  CHECK(feed(head + std::string(3000, 'a')) == REQ_READY);
  CHECK(g.len == head.size() + 3000);
}

static void aMultipartBodyIsRefused() {
  // No page sends one, and the library's multipart reader loops without end on a body that is cut short.
  CHECK(feed("POST / HTTP/1.1\r\nContent-Type: multipart/form-data; boundary=x\r\nContent-Length: 10\r\n\r\n") == REQ_BAD);
  CHECK(feed("POST / HTTP/1.1\r\ncontent-type:  Multipart/form-data; boundary=x\r\n\r\n") == REQ_BAD);
  // The library skips a vertical tab or a form feed in front of the value, so the check must not read past them.
  CHECK(feed("POST / HTTP/1.1\r\nContent-Type:\x0bmultipart/form-data; boundary=x\r\nContent-Length: 5\r\n\r\n--x\r\n") == REQ_BAD);
  CHECK(feed("POST / HTTP/1.1\r\nContent-Type:\x0cmultipart/form-data; boundary=x\r\nContent-Length: 5\r\n\r\n--x\r\n") == REQ_BAD);
}

static void headersTheLibraryWouldReadAnotherWayAreRefused() {
  // The check and the library must agree on where each header line ends and what the body length is.
  CHECK(feed("POST / HTTP/1.1\r\nX: a\nContent-Length: 50\r\n\r\n") == REQ_BAD);       // a line feed alone
  CHECK(feed("POST / HTTP/1.1\r\nX: a\rContent-Length: 50\r\n\r\n") == REQ_BAD);       // a carriage return alone
  CHECK(feed("POST / HTTP/1.1\r\nno colon here\r\nContent-Length: 5\r\n\r\nhello") == REQ_BAD);
  CHECK(feed("POST / HTTP/1.1\r\nContent-Length: 5\r\nContent-Length: 9\r\n\r\nhello") == REQ_BAD);
  CHECK(feed("POST / HTTP/1.1\r\nContent-Length: 5x\r\n\r\nhello") == REQ_BAD);
  CHECK(feed("POST / HTTP/1.1\r\nContent-Length: -5\r\n\r\nhello") == REQ_BAD);
  CHECK(feed("POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n") == REQ_BAD);
  // The library's text functions stop at a 0 byte: it would end the headers at this line.
  CHECK(feed(std::string("POST / HTTP/1.1\r\nA\0B: c\r\nContent-Length: 2\r\n\r\nhi", 48)) == REQ_BAD);
  CHECK(feed("GET /a\tb HTTP/1.1\r\nX:\ty\r\n\r\n") == REQ_READY);   // a tab is ordinary
  CHECK(feed(HEAD + "Content-Length: 3\r\n\r\n" + std::string("\x01\x00\x0b", 3)) == REQ_READY);   // the body may hold any byte
}

static void nothingIsTakenAfterTheVerdict() {
  CHECK(feed("GET / HTTP/1.1\r\n\r\n") == REQ_READY);
  size_t len = g.len;
  CHECK(g.feed('x') == REQ_READY);
  CHECK(g.len == len);
}

static const Test TESTS[] = {
  {"request guard: an ordinary GET is ready at the end of its headers", anOrdinaryGetIsReadyAtTheEndOfItsHeaders},
  {"request guard: a POST is ready when its whole body is there", aPostIsReadyWhenItsWholeBodyIsThere},
  {"request guard: a request with many fields is refused", aRequestWithManyFieldsIsRefused},
  {"request guard: a request that does not fit is refused", aRequestThatDoesNotFitIsRefused},
  {"request guard: a multipart body is refused", aMultipartBodyIsRefused},
  {"request guard: headers the library would read another way are refused", headersTheLibraryWouldReadAnotherWayAreRefused},
  {"request guard: nothing is taken after the verdict", nothingIsTakenAfterTheVerdict},
};

int main() { return runTests(TESTS); }
