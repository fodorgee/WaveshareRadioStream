#pragma once

#include "IniParser.h"
#include "Diagnostics.h"

class ConfigManager {
public:
  // Loads exactly once during setup. SD_MMC pins are passed from the main sketch.
  static bool loadAtBoot(RadioConfig &config, int clk, int cmd, int d0, int d1, int d2, int d3);
};
