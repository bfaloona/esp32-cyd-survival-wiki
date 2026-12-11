// Host unit tests for firmware/src/mapstore.h: how the waypoint list and the GPS track are written to the
// SD card (main.cpp). The card here is a stand-in that keeps files in memory.
#include <cstring>
#include <map>
#include <set>
#include <string>

#include "host_check.h"
#include "mapstore.h"

struct FakeFile {
  std::string *data = nullptr;
  bool full = false, lost = false;
  bool madeNow = false;     // the open made the file: the real library then gives a size that means nothing
  explicit operator bool() const { return data != nullptr; }
  size_t size() const { return madeNow ? 999999 : data->size(); }
  size_t print(const char *s) {
    if (full) return 0;
    if (!lost) *data += s;
    return strlen(s);
  }
  void close() {}
};

// Like the real card: a file can only be made inside a folder that exists.
struct FakeCard {
  std::set<std::string> folders;
  std::map<std::string, std::string> files;
  bool full = false;        // every write stores nothing and says so
  bool lost = false;        // every write reports success and stores nothing (the real card buffers a
                            // write, so a failure can show only when the file is closed)
  bool locked = false;      // no folder can be made

  bool exists(const char *path) { return folders.count(path) || files.count(path); }
  bool mkdir(const char *path) {
    if (locked) return false;
    folders.insert(path);
    return true;
  }
  bool remove(const char *path) { return files.erase(path) > 0; }
  FakeFile open(const char *path, const char *mode) {
    std::string p(path), folder = p.substr(0, p.rfind('/'));
    if (!folder.empty() && !folders.count(folder)) return {};
    if (mode[0] == 'r' && !files.count(p)) return {};
    bool madeNow = !files.count(p);
    if (mode[0] == 'w') files[p] = "";
    return {&files[p], full, lost, madeNow};
  }
};

static const Waypoint TWO[] = {{"START", 51.5, -0.1}, {"WP1", -33.123456, 151.2}};

static void waypointsAreWrittenOneLineEach() {
  FakeCard card;
  card.folders.insert("/maps");
  CHECK(wpWrite(card, TWO, 2));
  CHECK(card.files[F_WAYPOINTS] == "START\t51.500000\t-0.100000\nWP1\t-33.123456\t151.200000\n");
}

static void waypointsReplaceTheOldList() {
  FakeCard card;
  card.folders.insert("/maps");
  card.files[F_WAYPOINTS] = "OLD\t1.000000\t2.000000\n";
  CHECK(wpWrite(card, TWO, 1));
  CHECK(card.files[F_WAYPOINTS] == "START\t51.500000\t-0.100000\n");
  CHECK(wpWrite(card, TWO, 0));                        // "Clr pts": an empty list is a good save too
  CHECK(card.files[F_WAYPOINTS] == "");
}

// The stock SD card has no maps folder until the user copies map tiles to it.
static void waypointsAreSavedOnACardWithNoMapsFolder() {
  FakeCard card;
  CHECK(wpWrite(card, TWO, 2));
  CHECK(card.files.count(F_WAYPOINTS) == 1);
  CHECK(card.files[F_WAYPOINTS].find("START\t51.500000") == 0);
}

static void aFailedWaypointSaveIsReported() {
  FakeCard locked;
  locked.locked = true;                                // no maps folder and none can be made
  CHECK(!wpWrite(locked, TWO, 2));
  FakeCard full;
  full.folders.insert("/maps");
  full.full = true;                                    // the file opens but takes no data
  CHECK(!wpWrite(full, TWO, 2));
  FakeCard lost;
  lost.folders.insert("/maps");
  lost.lost = true;                                    // each write says it worked, but the file stays empty
  CHECK(!wpWrite(lost, TWO, 2));
}

static void trackPointsAreAddedAtTheEnd() {
  FakeCard card;
  card.folders.insert("/maps");
  CHECK(trkAppend(card, 51.5, -0.1));
  CHECK(trkAppend(card, 51.50012, -0.10034));
  CHECK(card.files[F_TRACK] == "51.500000,-0.100000\n51.500120,-0.100340\n");
}

static void trackIsSavedOnACardWithNoMapsFolder() {
  FakeCard card;
  CHECK(trkAppend(card, 51.5, -0.1));
  CHECK(card.files[F_TRACK] == "51.500000,-0.100000\n");
  FakeCard locked;
  locked.locked = true;
  CHECK(!trkAppend(locked, 51.5, -0.1));
  FakeCard lost;
  lost.folders.insert("/maps");
  lost.lost = true;
  CHECK(!trkAppend(lost, 51.5, -0.1));
}

static void trackFileStopsAtItsSizeLimit() {
  FakeCard card;
  card.folders.insert("/maps");
  card.files[F_TRACK] = std::string(TRACK_FILE_MAX, 'x');
  CHECK(!trkAppend(card, 51.5, -0.1));                 // not saved, and the caller is told
  CHECK(card.files[F_TRACK].size() == TRACK_FILE_MAX);
}

static const Test TESTS[] = {
  {"waypoints: written one line each", waypointsAreWrittenOneLineEach},
  {"waypoints: a save replaces the old list", waypointsReplaceTheOldList},
  {"waypoints: saved on a card with no maps folder", waypointsAreSavedOnACardWithNoMapsFolder},
  {"waypoints: a failed save is reported", aFailedWaypointSaveIsReported},
  {"track: points are added at the end", trackPointsAreAddedAtTheEnd},
  {"track: saved on a card with no maps folder", trackIsSavedOnACardWithNoMapsFolder},
  {"track: the file stops at its size limit", trackFileStopsAtItsSizeLimit},
};

int main() { return runTests(TESTS); }
