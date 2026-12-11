// Size limits for one request to the plain web server, with no Arduino code, so it also builds for the
// host tests (firmware/test/host). web.cpp feeds every request byte through one ReqGuard.
//
// The Arduino WebServer library has no limits of its own: it keeps the whole request line and body in
// memory and reserves one argument slot for each '&'. One request with a few thousand '&' asks for more
// memory than the board has, and the board restarts.
#pragma once
#include <stddef.h>

#define REQ_MAX_BYTES 4096   // request line + headers + body. The largest real request (a chat message) is under 1 KB
#define REQ_MAX_AMPS  48     // '&' in the whole request. The pages send 2 fields at most

struct ReqGuard {
  size_t bytes = 0;
  int amps = 0;
  bool tripped = false;      // a limit was passed: the request must be dropped

  // One byte arrived. False when it must not be handed on.
  bool take(int c) {
    if (tripped) return false;
    if (bytes >= REQ_MAX_BYTES || (c == '&' && amps >= REQ_MAX_AMPS)) { tripped = true; return false; }
    bytes++;
    if (c == '&') amps++;
    return true;
  }

  // How many of `avail` waiting bytes the reader may be told about.
  size_t room(size_t avail) const {
    if (tripped) return 0;
    size_t left = REQ_MAX_BYTES - bytes;
    return avail < left ? avail : left;
  }
};
