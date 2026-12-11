// Off-grid text messaging between boards over ESP-NOW (no router, no internet).
// Messages are broadcast with a hop count and re-broadcast by every board that hears them,
// so they can hop across more than two units. They are NOT encrypted. With a group key (meshSetKey) a
// board takes only packets from boards with the same key.
#pragma once
#include <Arduino.h>
#include "meshcore.h"   // MeshMsg, MeshPeer, meshDistanceM, meshBars and the packet rules

bool meshBegin(uint8_t channel, bool apActive);   // (re)start; apActive = the SurvivalWiki hotspot is running
void meshEnd();
bool meshActive();
// The group key from config.txt ("" = none). Call before meshBegin. With a key under 8 characters the
// mesh does not start, and meshKeyTooShort() says so.
void meshSetKey(const char *text);
bool meshKeyTooShort();
bool meshKeySet();
void meshLoop();                                  // call from loop()
bool meshSend(const char *text);
// For phones using the hotspot's chat page. Safe to call from the web server task: the message is
// queued and sent from meshLoop. `from` is the name the phone chose.
bool meshQueueSend(const char *from, const char *text);
int  meshSnapshot(MeshMsg *out, int max, uint32_t *latestSeq);   // thread-safe copy of the message log
uint32_t meshLastSeq();                           // sequence number of the newest message (0 = none yet)
uint32_t meshChangeCount();                       // goes up on any change to the log, including "got it" replies
int  meshCount();
const MeshMsg &meshAt(int i);                     // 0 = oldest
const char *meshName();
void meshSetName(const char *name);
// Share our GPS position in the hello pings (call with valid=false to stop sharing). Positions are NOT encrypted.
void meshSetMyPos(bool valid, double lat, double lon);
int   meshPeerList(MeshPeer *out, int max);       // strongest first

bool meshTakeNew();                               // true once per received message
int  meshUnread();
void meshMarkRead();
int  meshPeersHeard();                            // boards heard in the last 2 minutes (hello pings every 30 s)
#ifdef SHOT_SERIAL
void meshDemo();                                  // screenshot builds only
#endif
