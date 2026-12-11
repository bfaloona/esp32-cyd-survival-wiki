// The small test runner shared by the *_tests.cpp files beside it (host_tests.cpp has its own copy).
// See run.sh for how the tests are built and run.
#pragma once
#include <cmath>
#include <cstdio>
#include <cstring>

static int checksFailed = 0;

#define CHECK(cond) \
  do { \
    if (!(cond)) { \
      if (checksFailed < 20) printf("\n    line %d: CHECK(%s)", __LINE__, #cond); \
      checksFailed++; \
    } \
  } while (0)

// a is within tol of b
#define CHECK_NEAR(a, b, tol) \
  do { \
    double a_ = (a), b_ = (b); \
    if (!(std::fabs(a_ - b_) <= (tol))) { \
      if (checksFailed < 20) printf("\n    line %d: CHECK_NEAR(%s, %s): %.9g and %.9g", __LINE__, #a, #b, a_, b_); \
      checksFailed++; \
    } \
  } while (0)

// two C strings hold the same text
#define CHECK_STR(a, b) \
  do { \
    const char *a_ = (a), *b_ = (b); \
    if (strcmp(a_, b_) != 0) { \
      if (checksFailed < 20) printf("\n    line %d: CHECK_STR(%s, %s): \"%s\" and \"%s\"", __LINE__, #a, #b, a_, b_); \
      checksFailed++; \
    } \
  } while (0)

struct Test { const char *name; void (*run)(); };

template <int N>
int runTests(const Test (&tests)[N]) {
  // Unbuffered, and the name first: when a sanitizer stops the run, the log still shows which test was running.
  setvbuf(stdout, nullptr, _IONBF, 0);
  int failed = 0;
  for (const Test &t : tests) {
    checksFailed = 0;
    printf("%s ... ", t.name);
    t.run();
    printf("%s\n", checksFailed ? "\n  FAIL" : "PASS");
    if (checksFailed) failed++;
  }
  printf("%d tests, %d failed\n", N, failed);
  return failed ? 1 : 0;
}
