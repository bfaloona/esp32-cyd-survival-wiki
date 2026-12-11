# Host unit tests

These tests run the firmware's logic on a desktop computer. They need a C++ compiler and bash: no PlatformIO, no ESP32 toolchain and no board.

Run all of them from the repo root:

```
bash firmware/test/host/run.sh
```

Run one or two areas by name:

```
bash firmware/test/host/run.sh gps mesh
```

Use another compiler with `CXX=clang++ bash firmware/test/host/run.sh`. On Windows, use Git Bash with a MinGW `g++`.

## What is covered

Each test file includes a header from `firmware/src/` that the firmware itself is built from, so the tests run the same code as the board.

| Test file | Firmware header | Used by | Covers |
|---|---|---|---|
| `host_tests.cpp` | `utf8.h`, `th_strings.h` | `l10n.cpp`, `doc.cpp`, `main.cpp` | UTF-8 decoding, Thai letter clusters, the Thai string table |
| `gps_tests.cpp` | `nmea.h` | `gps.cpp` | NMEA checksum, GGA and RMC sentences, UTC time, stale fix rules |
| `mesh_tests.cpp` | `meshcore.h` | `mesh.cpp` | Packet layout, duplicate filter, hop count, "got it" replies, message log, nearby boards, signal distance |
| `doc_tests.cpp` | `doctext.h` | `doc.cpp` | UTF-8 to ASCII clean-up, inline Markdown removal, line wrapping (English and Thai) |
| `geo_tests.cpp` | `geo.h` | `main.cpp` | Distance, bearing, map tile position, `center.txt`, trip stats |
| `time_tests.cpp` | `timecalc.h` | `main.cpp`, `nmea.h` | Dates, time zones, clock text, sun position, sunrise and sunset, the sunset alarm window |
| `textparse_tests.cpp` | `textparse.h` | `main.cpp` | Tab-separated catalog rows, `config.txt` rules, hex colors |
| `web_tests.cpp` | `webtext.h` | `web.cpp` | JSON and QR escaping, form decoding, chat names, map file paths, phone positions |
| `mapstore_tests.cpp` | `mapstore.h` | `main.cpp` | Saving the waypoint list and the GPS track: file format, a card with no maps folder, a failed save |
| `meshauth_tests.cpp` | `meshauth.h` | `mesh.cpp` | The mesh group key: SHA-256 and HMAC against published values, and which packets a board with a key takes. |
| `phonegate_tests.cpp` | `phonegate.h` | `gps.cpp`, `web.cpp` | Which phone on the hotspot may set the board's position: one phone, after the board's user allows it. |
| `reqguard_tests.cpp` | `reqguard.h` | `web.cpp` | The size limits on one request to the plain web server. |
| `touch_tests.cpp` | `touchcal.h` | `touch28.h` | Touch calibration from three taps, raw reading to pixel |
| `l10n_tests.cpp` | `th_lookup.h` | `l10n.cpp` | English to Thai lookup, the "6 arts." count rule |
| `tables_tests.cpp` | `triage.h`, `config.h` | `main.cpp` | The triage question tree, night colors, size limits |

## What is not covered

The tests do not touch the display, the touch chip, the SD card, Wi-Fi, the ESP-NOW radio or the GPS serial port. Screen drawing, the Thai glyph renderer and the page layout in `doc.cpp` still need a board.

## How the tests are built

`run.sh` builds each test file twice, as the English firmware and as the Thai firmware (`-DLANG_TH=1`), and runs both.

A compiler with no sanitizer libraries (MinGW on Windows) can build with `SAN= bash firmware/test/host/run.sh`. That run does not catch a read past the end of a buffer, so the sanitizer run in CI stays the reference.

- `-funsigned-char`: plain `char` is unsigned on the ESP32. With this flag, bytes above 0x7F behave on the desktop as they do on the board.
- `-fsanitize=address,undefined`: a read or write past a buffer stops the run. Several tests depend on this.

## Add a test

1. Put the logic in a header in `firmware/src/` that includes no Arduino header. Pass in what the board would supply (the time from `millis()`, a text width, a random number) as a parameter.
2. Add a `static void` test function to the matching `*_tests.cpp` file, or start a new file from a short one such as `touch_tests.cpp`. `run.sh` picks up every file named `*_tests.cpp`.
3. Add the function to the `TESTS` list at the end of the file.

## Phone page check

`mappage_share_check.js` runs the GPS sharing code of the phone map page (`firmware/src/mappage.h`) with stand-ins for the browser. `run.sh` does not run it, because it needs Node.js.

```
node firmware/test/host/mappage_share_check.js firmware/src/mappage.h
```
