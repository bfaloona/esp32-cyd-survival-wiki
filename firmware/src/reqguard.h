// Collects and checks one whole request to the plain web server, with no Arduino code, so it also builds
// for the host tests (firmware/test/host). web.cpp hands the request to the web server library only after
// the verdict is REQ_READY, and the library then reads it from this buffer, never from the network.
//
// The Arduino WebServer library has no limits of its own: it keeps the whole request in memory, reserves
// one argument slot for each '&' (a few thousand ask for more memory than the board has), waits seconds
// for a body that does not come, and loops without end on a multipart body that is cut short.
#pragma once
#include <stddef.h>
#include <string.h>

#define REQ_MAX_BYTES 4096   // request line + headers + body. The largest real request (a chat message) is under 1 KB
#define REQ_MAX_AMPS  48     // '&' in the whole request. The pages send 2 fields at most

enum ReqState : unsigned char {
  REQ_MORE,    // not complete yet
  REQ_READY,   // complete and inside the limits
  REQ_BAD,     // over a limit, or of a form the library and this check could read in different ways
};

struct ReqGuard {
  char buf[REQ_MAX_BYTES];
  size_t len = 0;
  size_t headEnd = 0;        // bytes up to and with the empty line that ends the headers. 0 = not seen yet
  size_t bodyLen = 0;        // from Content-Length
  int amps = 0;
  ReqState state = REQ_MORE;

  void reset() { len = headEnd = bodyLen = 0; amps = 0; state = REQ_MORE; }

  static char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }

  // True when the header line [p, e) has the name `name` (lower case, with its ':'). Sets v to the value.
  static bool header(const char *p, const char *e, const char *name, const char *&v) {
    size_t n = strlen(name);
    if ((size_t)(e - p) < n) return false;
    for (size_t i = 0; i < n; i++) if (lower(p[i]) != name[i]) return false;
    v = p + n;
    while (v < e && (*v == ' ' || *v == '\t')) v++;
    return true;
  }

  // Reads the complete headers. False when the request must be refused.
  bool headOk() {
    bool sawLength = false;
    const char *p = buf, *end = buf + headEnd - 2;       // end: the start of the empty line
    for (int line = 0; p < end; line++) {
      const char *e = p;
      while (*e != '\r') e++;                            // every line ends in CR LF: feed() refused any other
      const char *v;
      if (line > 0) {
        if (!memchr(p, ':', (size_t)(e - p))) return false;   // the library would end the headers here
        if (header(p, e, "content-length:", v)) {
          if (sawLength || v == e) return false;
          size_t n = 0;
          for (; v < e && *v >= '0' && *v <= '9'; v++) { n = n * 10 + (size_t)(*v - '0'); if (n > REQ_MAX_BYTES) return false; }
          while (v < e && (*v == ' ' || *v == '\t')) v++;
          if (v != e) return false;
          sawLength = true;
          bodyLen = n;
        } else if (header(p, e, "content-type:", v)) {
          const char *m = "multipart/";
          size_t i = 0;
          while (m[i] && v + i < e && lower(v[i]) == m[i]) i++;
          if (!m[i]) return false;
        } else if (header(p, e, "transfer-encoding:", v)) {
          return false;                                  // a body with no length up front
        }
      }
      p = e + 2;
    }
    return bodyLen <= REQ_MAX_BYTES - headEnd;
  }

  // One byte arrived. After REQ_READY or REQ_BAD nothing more is taken.
  ReqState feed(int c) {
    if (state != REQ_MORE) return state;
    if (len >= REQ_MAX_BYTES || (c == '&' && ++amps > REQ_MAX_AMPS)) return state = REQ_BAD;
    if (!headEnd) {
      // A CR without its LF, or a LF without its CR, would let the library split the lines another way.
      bool afterCr = len > 0 && buf[len - 1] == '\r';
      if ((c == '\n') != afterCr) return state = REQ_BAD;
      // The library's text functions stop at a 0 byte, and it skips a vertical tab or a form feed that
      // header() does not. No real request line or header holds a control byte other than a tab.
      if ((c < 0x20 && c != '\t' && c != '\r' && c != '\n') || c == 0x7f) return state = REQ_BAD;
    }
    buf[len++] = (char)c;
    if (!headEnd) {
      if (len < 4 || memcmp(buf + len - 4, "\r\n\r\n", 4) != 0) return REQ_MORE;
      headEnd = len;
      if (!headOk()) return state = REQ_BAD;
    }
    return state = (len - headEnd >= bodyLen) ? REQ_READY : REQ_MORE;
  }
};
