#pragma once

class UsbStorage {
public:
  // Starts TinyUSB CDC + MSC. MSC exposes the existing "ffat" partition
  // through the ESP-IDF wear-levelling layer after FFat has been unmounted.
  static bool begin();
  static bool ready();
};
