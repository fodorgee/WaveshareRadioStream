#pragma once

#include <Arduino.h>

#include "IniParser.h"

// Fetches an optional remote replacement for the local [stations] list, per
// [remote_cfg]'s use_remote_cfg / remote_station_list. Any failure here is
// non-fatal: the caller is expected to keep using its already-loaded local
// stations when fetch() returns false.
class RemoteStationList {
public:
  // Fetches and parses the remote station list at `url`. On success, fills
  // stations[]/stationNames[] (MAX_STATIONS-sized arrays) and stationCount,
  // and returns true. On any failure -- Wi-Fi not connected, a bad URL, an
  // HTTP error, an oversized or empty response, or a response with no
  // usable station entries -- leaves the output arrays untouched, returns
  // false, and reports a human-readable reason in errorOut.
  static bool fetch(const String &url, String stations[MAX_STATIONS], String stationNames[MAX_STATIONS], uint8_t &stationCount, String &errorOut);
};
