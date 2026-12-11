// The board's own files in the maps folder of the SD card: the waypoint list and the GPS track. No Arduino
// code, so it also builds for the host tests (firmware/test/host). The card is passed in: main.cpp passes
// SD, and the tests pass a small stand-in.
#pragma once
#include <stddef.h>
#include <stdio.h>

#define D_MAPS      "/maps"
#define F_WAYPOINTS "/maps/waypoints.txt"
#define F_TRACK     "/maps/track.csv"
#define TRACK_FILE_MAX 150000   // bytes: the track file stops growing here

struct Waypoint { char name[12]; double lat, lon; };

// The stock SD card has no maps folder until the user copies map tiles to it, and a file cannot be made
// in a folder that does not exist.
template <class Card>
bool mapsFolderReady(Card &card) { return card.exists(D_MAPS) || card.mkdir(D_MAPS); }

// Adds one line to an open file. False when the card did not take all of it.
template <class Out>
bool mapsPutLine(Out &f, const char *line, int len, size_t cap) {
  return len > 0 && (size_t)len < cap && f.print(line) == (size_t)len;
}

// The size of a file on the card, 0 when there is none. Read through a file opened for reading: the size
// of a file that the open itself has just made is not set by the SD library.
template <class Card>
size_t mapsFileSize(Card &card, const char *path) {
  if (!card.exists(path)) return 0;
  auto f = card.open(path, "r");
  if (!f) return 0;
  size_t have = f.size();
  f.close();
  return have;
}

// True when the file is on the card with `bytes` bytes. The card buffers a write, so a failed write can
// pass print() and show only after close(): the size on the card is the proof that the data arrived.
template <class Card>
bool mapsFileHas(Card &card, const char *path, size_t bytes) {
  return card.exists(path) && mapsFileSize(card, path) == bytes;
}

// Writes the whole waypoint list to the card, one "name<TAB>lat<TAB>lon" line each. False when the list
// is not on the card afterwards: the caller must tell the user.
template <class Card>
bool wpWrite(Card &card, const Waypoint *w, int n) {
  if (!mapsFolderReady(card)) return false;
  card.remove(F_WAYPOINTS);
  auto f = card.open(F_WAYPOINTS, "w");
  if (!f) return false;
  bool ok = true;
  size_t bytes = 0;
  for (int i = 0; i < n; i++) {
    char line[64];
    int len = snprintf(line, sizeof(line), "%s\t%.6f\t%.6f\n", w[i].name, w[i].lat, w[i].lon);
    if (mapsPutLine(f, line, len, sizeof(line))) bytes += len; else ok = false;
  }
  f.close();
  return ok && mapsFileHas(card, F_WAYPOINTS, bytes);
}

// Adds one point to the end of the track file. False when the point was not saved (no card space, or
// the file is at TRACK_FILE_MAX).
template <class Card>
bool trkAppend(Card &card, double lat, double lon) {
  if (!mapsFolderReady(card)) return false;
  size_t bytes = mapsFileSize(card, F_TRACK);
  if (bytes >= TRACK_FILE_MAX) return false;
  auto f = card.open(F_TRACK, "a");
  if (!f) return false;
  char line[40];
  int len = snprintf(line, sizeof(line), "%.6f,%.6f\n", lat, lon);
  bool ok = mapsPutLine(f, line, len, sizeof(line));
  f.close();
  return ok && mapsFileHas(card, F_TRACK, bytes + len);
}
