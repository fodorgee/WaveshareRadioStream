#include "WifiSecrets.h"

#include <Preferences.h>

namespace {
const char *const kNamespace = "wifisecrets";

String ssidKey(uint8_t slot) {
  return "s" + String(slot);
}

String passKey(uint8_t slot) {
  return "p" + String(slot);
}
}

bool WifiSecrets::save(uint8_t slot, const String &ssid, const String &password) {
  Preferences prefs;
  if (!prefs.begin(kNamespace, false)) return false;

  bool ok = prefs.putString(ssidKey(slot).c_str(), ssid) > 0;
  ok = ok && prefs.putString(passKey(slot).c_str(), password) > 0;

  prefs.end();
  return ok;
}

bool WifiSecrets::load(uint8_t slot, const String &ssid, String &passwordOut) {
  Preferences prefs;
  if (!prefs.begin(kNamespace, true)) return false;  // read-only

  const bool hasEntry = prefs.isKey(passKey(slot).c_str());
  String storedSsid = prefs.getString(ssidKey(slot).c_str(), "");
  String storedPassword = hasEntry ? prefs.getString(passKey(slot).c_str(), "") : "";

  prefs.end();

  if (!hasEntry || storedSsid != ssid) {
    return false;
  }

  passwordOut = storedPassword;
  return true;
}

void WifiSecrets::clear(uint8_t slot) {
  Preferences prefs;
  if (!prefs.begin(kNamespace, false)) return;
  prefs.remove(ssidKey(slot).c_str());
  prefs.remove(passKey(slot).c_str());
  prefs.end();
}
