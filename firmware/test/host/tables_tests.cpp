// Host unit tests for the data built into the firmware: the triage question tree (triage.h) and the
// colors and limits in config.h. A slip in these tables shows up on the board as a dead button or a
// cut-off page, so the tests check that the tables agree with the code that reads them.
#include <cstdint>
#include <cstring>

#include "host_check.h"
#include "config.h"
#include "triage.h"

bool gNightUI = false;   // config.h expects the firmware to define this

static const int TRI_OPTS = (int)(sizeof(TRIAGE[0].o) / sizeof(TRIAGE[0].o[0]));
static const int TRI_STACK = 8;   // main.cpp keeps this many "Back" steps (triStack)

static int nodeIndex(const char *id) {
  for (int k = 0; k < N_TRIAGE; k++) if (!strcmp(TRIAGE[k].id, id)) return k;
  return -1;
}
static bool isGuide(const char *to) { return !strncmp(to, "g:", 2); }
// A target that opens a guide or a screen, not another question. "x:lost" is the one screen main.cpp knows (triPick).
static bool isLeaf(const char *to) { return isGuide(to) || !strcmp(to, "x:lost"); }

static void triageStartsAtRoot() {
  CHECK(N_TRIAGE > 0);
  CHECK(!strcmp(TRIAGE[0].id, "root"));       // the Triage button opens TRIAGE[0]
}

static void triageNodesAreComplete() {
  for (int k = 0; k < N_TRIAGE; k++) {
    const TriNode &nd = TRIAGE[k];
    CHECK(nd.id && nd.id[0]);
    CHECK(nd.q && nd.q[0]);
    CHECK(nd.n >= 1 && nd.n <= TRI_OPTS);
    for (int i = 0; i < TRI_OPTS; i++) {
      bool used = i < nd.n;
      // n must match the rows that are filled in: a short count hides an answer, a long one draws an empty button
      CHECK(used == (nd.o[i].label != nullptr));
      if (used) {
        CHECK(nd.o[i].label[0] != 0);
        CHECK(nd.o[i].to && nd.o[i].to[0]);
      }
    }
    if (checksFailed) { printf("\n    node %d", k); return; }
  }
}

static void triageIdsAreUnique() {
  for (int a = 0; a < N_TRIAGE; a++)
    for (int b = a + 1; b < N_TRIAGE; b++) CHECK(strcmp(TRIAGE[a].id, TRIAGE[b].id) != 0);
}

static void triageAnswersLeadSomewhere() {
  for (int k = 0; k < N_TRIAGE; k++)
    for (int i = 0; i < TRIAGE[k].n && i < TRI_OPTS; i++) {
      const char *to = TRIAGE[k].o[i].to;
      if (!to) { CHECK(false); continue; }
      if (isGuide(to)) CHECK(to[2] != 0);     // "g:" plus a guide id
      else if (!isLeaf(to) && nodeIndex(to) < 0) { CHECK(false); printf("\n    %s -> %s: no such node", TRIAGE[k].id, to); }
    }
}

// Longest chain of questions from node k. -1 when a chain comes back to a node it has passed (a loop).
static int depthFrom(int k, bool *onPath) {
  if (onPath[k]) return -1;
  onPath[k] = true;
  int deepest = 0;
  for (int i = 0; i < TRIAGE[k].n && i < TRI_OPTS; i++) {
    const char *to = TRIAGE[k].o[i].to;
    int next = (to && !isLeaf(to)) ? nodeIndex(to) : -1;
    if (next < 0) continue;
    int d = depthFrom(next, onPath);
    if (d < 0) return -1;
    if (d + 1 > deepest) deepest = d + 1;
  }
  onPath[k] = false;
  return deepest;
}

static void triageHasNoLoopsAndFitsTheBackStack() {
  bool onPath[N_TRIAGE] = {};
  int depth = depthFrom(0, onPath);
  CHECK(depth >= 0);                          // no question leads back to an earlier one
  CHECK(depth <= TRI_STACK);                  // deeper than this and Back would skip a question
}

static void triageEveryNodeIsReachable() {
  bool seen[N_TRIAGE] = {};
  int queue[N_TRIAGE], head = 0, tail = 0;
  queue[tail++] = 0; seen[0] = true;
  while (head < tail) {
    const TriNode &nd = TRIAGE[queue[head++]];
    for (int i = 0; i < nd.n && i < TRI_OPTS; i++) {
      const char *to = nd.o[i].to;
      int next = (to && !isLeaf(to)) ? nodeIndex(to) : -1;
      if (next >= 0 && !seen[next]) { seen[next] = true; queue[tail++] = next; }
    }
  }
  for (int k = 0; k < N_TRIAGE; k++)
    if (!seen[k]) { CHECK(false); printf("\n    node '%s' cannot be reached from root", TRIAGE[k].id); }
}

// ---------- config.h ----------

static void nightColorsAreOffByDefault() {
  gNightUI = false;
  for (uint32_t c = 0; c <= 0xFFFF; c += 0x0111) CHECK(NC((uint16_t)c) == c);
}

static void nightColorsAreRedOnly() {
  gNightUI = true;
  for (uint32_t c = 0; c <= 0xFFFF; c++) {
    if (NC((uint16_t)c) & 0x07FF) { CHECK(false); break; }   // any green or blue would spoil night vision
  }
  CHECK(NC(0x0000) == 0x0000);
  CHECK(NC(0xFFFF) == 0xF800);                // white becomes full red
  CHECK(NC(0x07E0) > NC(0xF800));             // green looks brighter than red, so it maps to a brighter shade
  CHECK(NC(0xF800) > NC(0x001F));             // and red brighter than blue
  gNightUI = false;
}

static void nightKeepsTextReadableOnTheBackground() {
  gNightUI = true;
  CHECK(C_TEXT > C_MUTED);
  CHECK(C_MUTED > C_PANEL);
  CHECK(C_TEXT > C_BG && C_ACCENT > C_BG);
  gNightUI = false;
}

static void limitsFitTheCodeThatUsesThem() {
  // doc.h stores text offsets and lengths in 16 bits.
  CHECK(MAX_DOC_BYTES <= 65535);
#ifdef LANG_TH
  CHECK(MAX_DOC_BYTES == 32768);
#else
  CHECK(MAX_DOC_BYTES == 24576);
#endif
  CHECK(CONTENT_H == SCR_H - HEADER_H - FOOTER_H);
  CHECK(CONTENT_H > 0 && CONTENT_H / ROW_H >= 4);   // room for at least a few list rows
  CHECK(strlen(FW_VERSION) >= 5);             // "1.7.0" style
}

static const Test TESTS[] = {
  {"triage: the table starts at root", triageStartsAtRoot},
  {"triage: every node has a question and matching answer count", triageNodesAreComplete},
  {"triage: node ids are unique", triageIdsAreUnique},
  {"triage: every answer leads to a node, a guide or a known screen", triageAnswersLeadSomewhere},
  {"triage: no loops, and no deeper than the Back stack", triageHasNoLoopsAndFitsTheBackStack},
  {"triage: every node can be reached from root", triageEveryNodeIsReachable},
  {"config: night colors are off by default", nightColorsAreOffByDefault},
  {"config: night colors are red only", nightColorsAreRedOnly},
  {"config: night text stays readable", nightKeepsTextReadableOnTheBackground},
  {"config: limits fit the code that uses them", limitsFitTheCodeThatUsesThem},
};

int main() { return runTests(TESTS); }
