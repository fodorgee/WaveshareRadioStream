#pragma once

#include <Arduino.h>

class StorageManager {
public:
  static bool beginSd(int clk, int cmd, int d0, int d1, int d2, int d3);
  static bool sdConfigExists();
  static bool readSdConfig(String &contents);
  static void endSd();

  // Never formats the partition. A failed mount is reported to the caller.
  static bool beginInternal();
  static bool internalConfigExists();
  static bool readInternalConfig(String &contents);
  static bool copySdConfigToInternal();
  static void endInternal();
  static bool internalMounted();
};
