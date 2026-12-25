#pragma once

#include <Arduino.h>

// Keep the existing radio's station limit unchanged.
#ifndef MAX_STATIONS
#define MAX_STATIONS 9
#endif

struct RadioConfig {
  String ssid;
  String password;
  String stations[MAX_STATIONS];
  uint8_t stationCount = 0;
};

class IniParser {
public:
  // Parses a complete INI document without modifying the source text.
  // Unknown sections and keys are accepted and ignored.
  static bool parse(const String &contents, RadioConfig &config, String &error);
};
