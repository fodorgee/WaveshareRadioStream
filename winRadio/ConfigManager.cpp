#include "ConfigManager.h"
#include "StorageManager.h"
#include "WifiSecrets.h"

namespace {
enum FileState {
  FILE_MISSING,
  FILE_VALID,
  FILE_MALFORMED
};

FileState validateFile(bool exists, bool readable, const String &contents, RadioConfig &config) {
  if (!exists) return FILE_MISSING;
  if (!readable) return FILE_MALFORMED;
  String error;
  return IniParser::parse(contents, config, error) ? FILE_VALID : FILE_MALFORMED;
}

// Moves any plaintext Wi-Fi passwords out of the in-memory config into NVS,
// resolves any <stored> markers back into usable plaintext for this boot, and
// rewrites only the affected ssid_N_pass lines in the on-disk copy so no
// plaintext password is ever left exposed through the USB-exposed FFat volume.
void reconcileWifiSecrets(RadioConfig &config, const String &rawText) {
  bool shouldRedact[MAX_WIFI_NETWORKS + 1] = { false };
  bool anyRedaction = false;

  for (uint8_t i = 0; i < config.wifiCount; ++i) {
    const uint8_t fileNumber = config.wifiFileNumber[i];

    switch (config.passwordState[i]) {
      case WifiPasswordState::PLAINTEXT:
        if (WifiSecrets::save(fileNumber, config.ssids[i], config.passwords[i])) {
          shouldRedact[fileNumber] = true;
          anyRedaction = true;
        } else {
          diagnostics.setTemporary("Could not store Wi-Fi password for SSID_" + String(fileNumber), 10000);
        }
        break;

      case WifiPasswordState::STORED: {
        String storedPassword;
        if (WifiSecrets::load(fileNumber, config.ssids[i], storedPassword)) {
          config.passwords[i] = storedPassword;
        } else {
          config.passwords[i] = "";
          diagnostics.setTemporary("Stored Wi-Fi password missing or stale for SSID_" + String(fileNumber), 10000);
        }
        break;
      }

      case WifiPasswordState::BLANK:
        WifiSecrets::clear(fileNumber);
        break;
    }
  }

  if (anyRedaction) {
    String sanitizedText;
    IniParser::redactWifiPasswords(rawText, shouldRedact, WIFI_PASSWORD_STORED_TOKEN, sanitizedText);
    if (!StorageManager::writeInternalConfig(sanitizedText)) {
      diagnostics.setTemporary("Could not sanitize stored Wi-Fi passwords on disk", 10000);
    }
  }
}
}

bool ConfigManager::loadAtBoot(RadioConfig &config, int clk, int cmd, int d0, int d1, int d2, int d3) {
  diagnostics.clear();
  config = RadioConfig();

  const bool sdFound = StorageManager::beginSd(clk, cmd, d0, d1, d2, d3);
  const bool internalReady = StorageManager::beginInternal();

  String sdText;
  String internalText;
  const bool sdExists = sdFound && StorageManager::sdConfigExists();
  const bool sdReadable = sdExists && StorageManager::readSdConfig(sdText);
  const bool internalExists = internalReady && StorageManager::internalConfigExists();
  const bool internalReadable = internalExists && StorageManager::readInternalConfig(internalText);

  RadioConfig sdConfig;
  RadioConfig internalConfig;
  const FileState sdState = validateFile(sdExists, sdReadable, sdText, sdConfig);
  const FileState internalState = validateFile(internalExists, internalReadable, internalText, internalConfig);

  bool loaded = false;
  bool haveAuthoritativeInternalText = false;
  String authoritativeInternalText;

  // A valid SD file always wins and is copied byte-for-byte to internal FFat.
  if (sdState == FILE_VALID) {
    config = sdConfig;
    loaded = true;

    if (internalReady) {
      if (StorageManager::copySdConfigToInternal()) {
        // Re-read the verified internal copy so the active settings are sourced
        // from the same file that will be available to the host after boot.
        String copiedText;
        RadioConfig copiedConfig;
        String copiedError;
        if (StorageManager::readInternalConfig(copiedText) &&
            IniParser::parse(copiedText, copiedConfig, copiedError)) {
          config = copiedConfig;
          authoritativeInternalText = copiedText;
          haveAuthoritativeInternalText = true;
        } else {
          diagnostics.setFatal("Internal config copy could not be revalidated");
        }
      } else {
        diagnostics.setFatal("SD config valid, but internal copy failed");
      }
    } else {
      diagnostics.setTemporary("Internal storage unavailable; using SD config", 10000);
    }
  } else if (internalState == FILE_VALID) {
    config = internalConfig;
    loaded = true;
    authoritativeInternalText = internalText;
    haveAuthoritativeInternalText = true;

    if (sdFound && sdState == FILE_MISSING) {
      diagnostics.setTemporary("SDcard found but missing config.txt. Using internal config.txt", 10000);
    } else if (sdFound && sdState == FILE_MALFORMED) {
      diagnostics.setTemporary("SDcard config malformed. Using internal config.txt", 10000);
    }
  } else {
    String fatalMessage;
    if (!sdFound) {
      fatalMessage = (internalState == FILE_MALFORMED)
        ? "No SDcard and malformed internal config.txt. Please initialize."
        : "No SDcard and no config.txt found. Please initialize.";
    } else if (sdState == FILE_MISSING) {
      fatalMessage = (internalState == FILE_MALFORMED)
        ? "SDcard found but no config.txt. Please initialize."
        : "SDcard found, no config.txt. Please initialize.";
    } else {
      fatalMessage = (internalState == FILE_MALFORMED)
        ? "SDcard found but malformed config.txt. Please initialize."
        : "SDcard found, improper config.txt. Please initialize.";
    }
    diagnostics.setFatal(fatalMessage);
  }

  if (loaded && haveAuthoritativeInternalText && internalReady) {
    reconcileWifiSecrets(config, authoritativeInternalText);
  }

  StorageManager::endSd();
  StorageManager::endInternal();
  return loaded;
}
