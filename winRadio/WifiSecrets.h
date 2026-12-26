#pragma once

#include <Arduino.h>

// Stores Wi-Fi passwords in NVS (via the Preferences library) instead of in
// config.txt on the ffat partition, which is exposed to the host as a USB
// mass-storage drive. NVS lives in its own separate flash partition that is
// never opened by UsbStorage, so secrets saved here are not reachable over
// USB.
//
// Entries are keyed by the 1-based "slot" number matching the ssid_N/
// ssid_N_pass numbering in config.txt (independent of any gaps or
// reordering), not by array position after compaction.
class WifiSecrets {
public:
  // Stores ssid+password for the given file slot, overwriting any previous
  // entry for that slot. Returns false only if the NVS write itself fails.
  static bool save(uint8_t slot, const String &ssid, const String &password);

  // Loads the password previously stored for this slot into passwordOut.
  // Returns false, and leaves passwordOut untouched, if nothing is stored
  // for this slot, or if the SSID stored for it no longer matches `ssid`
  // (a stale entry left over from a since-changed SSID_N).
  static bool load(uint8_t slot, const String &ssid, String &passwordOut);

  // Removes any stored secret for this slot, e.g. when it becomes <blank>
  // or is removed from config.txt entirely.
  static void clear(uint8_t slot);
};
