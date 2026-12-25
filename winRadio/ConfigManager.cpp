#include "ConfigManager.h"
#include "StorageManager.h"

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

  StorageManager::endSd();
  StorageManager::endInternal();
  return loaded;
}
