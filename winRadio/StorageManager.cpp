#include "StorageManager.h"

#include "FS.h"
#include "SD_MMC.h"
#include "FFat.h"
#include <string.h>

namespace {
static const char *CONFIG_PATH = "/config.txt";
static const char *TEMP_PATH = "/.config-copy.tmp";
static const char *BACKUP_PATH = "/.config-copy.bak";
static const size_t MAX_CONFIG_BYTES = 8192;
static bool sdMounted = false;
static bool fatMounted = false;

bool readTextFile(fs::FS &filesystem, const char *path, String &contents) {
  contents = "";
  File file = filesystem.open(path, FILE_READ);
  if (!file || file.isDirectory()) {
    if (file) file.close();
    return false;
  }

  const size_t fileSize = file.size();
  if (fileSize == 0 || fileSize > MAX_CONFIG_BYTES) {
    file.close();
    return false;
  }

  contents.reserve(fileSize);
  uint8_t buffer[256];
  while (file.available()) {
    size_t count = file.read(buffer, sizeof(buffer));
    if (count == 0) break;
    for (size_t i = 0; i < count; ++i) contents += (char)buffer[i];
  }
  file.close();
  return contents.length() == fileSize;
}

bool filesMatch(const char *sourcePath, const char *targetPath) {
  File source = SD_MMC.open(sourcePath, FILE_READ);
  File target = FFat.open(targetPath, FILE_READ);
  if (!source || !target || source.isDirectory() || target.isDirectory() || source.size() != target.size()) {
    if (source) source.close();
    if (target) target.close();
    return false;
  }

  uint8_t sourceBuffer[256];
  uint8_t targetBuffer[256];
  bool equal = true;
  while (source.available()) {
    size_t sourceCount = source.read(sourceBuffer, sizeof(sourceBuffer));
    size_t targetCount = target.read(targetBuffer, sizeof(targetBuffer));
    if (sourceCount == 0 || sourceCount != targetCount || memcmp(sourceBuffer, targetBuffer, sourceCount) != 0) {
      equal = false;
      break;
    }
  }
  source.close();
  target.close();
  return equal;
}
}

bool StorageManager::beginSd(int clk, int cmd, int d0, int d1, int d2, int d3) {
  if (sdMounted) return SD_MMC.cardType() != CARD_NONE;
  if (!SD_MMC.setPins(clk, cmd, d0, d1, d2, d3)) return false;
  if (!SD_MMC.begin()) {
    SD_MMC.end();
    return false;
  }
  if (SD_MMC.cardType() == CARD_NONE) {
    SD_MMC.end();
    return false;
  }
  sdMounted = true;
  return true;
}

bool StorageManager::sdConfigExists() {
  return sdMounted && SD_MMC.exists(CONFIG_PATH);
}

bool StorageManager::readSdConfig(String &contents) {
  return sdMounted && readTextFile(SD_MMC, CONFIG_PATH, contents);
}

void StorageManager::endSd() {
  if (sdMounted) SD_MMC.end();
  sdMounted = false;
}

bool StorageManager::beginInternal() {
  if (fatMounted) return true;
  // formatOnFail=false is deliberate: never erase user data automatically.
  fatMounted = FFat.begin(false, "/ffat", 10, "ffat");
  return fatMounted;
}

bool StorageManager::internalConfigExists() {
  return fatMounted && FFat.exists(CONFIG_PATH);
}

bool StorageManager::readInternalConfig(String &contents) {
  return fatMounted && readTextFile(FFat, CONFIG_PATH, contents);
}

bool StorageManager::copySdConfigToInternal() {
  if (!sdMounted || !fatMounted || !SD_MMC.exists(CONFIG_PATH)) return false;

  if (FFat.exists(TEMP_PATH) && !FFat.remove(TEMP_PATH)) return false;

  File source = SD_MMC.open(CONFIG_PATH, FILE_READ);
  File target = FFat.open(TEMP_PATH, FILE_WRITE);
  if (!source || !target || source.isDirectory() || target.isDirectory()) {
    if (source) source.close();
    if (target) target.close();
    if (FFat.exists(TEMP_PATH)) FFat.remove(TEMP_PATH);
    return false;
  }

  uint8_t buffer[512];
  bool writeOk = true;
  while (source.available()) {
    size_t count = source.read(buffer, sizeof(buffer));
    if (count == 0 || target.write(buffer, count) != count) {
      writeOk = false;
      break;
    }
  }
  target.flush();
  target.close();
  source.close();

  if (!writeOk || !filesMatch("/config.txt", TEMP_PATH)) {
    FFat.remove(TEMP_PATH);
    return false;
  }

  // Recover an interrupted previous replacement if its backup is the only copy.
  if (FFat.exists(BACKUP_PATH) && !FFat.exists(CONFIG_PATH)) {
    if (!FFat.rename(BACKUP_PATH, CONFIG_PATH)) return false;
  }

  if (FFat.exists(BACKUP_PATH) && !FFat.remove(BACKUP_PATH)) {
    FFat.remove(TEMP_PATH);
    return false;
  }

  const bool hadOldConfig = FFat.exists(CONFIG_PATH);
  if (hadOldConfig && !FFat.rename(CONFIG_PATH, BACKUP_PATH)) {
    FFat.remove(TEMP_PATH);
    return false;
  }

  if (!FFat.rename(TEMP_PATH, CONFIG_PATH)) {
    if (hadOldConfig) FFat.rename(BACKUP_PATH, CONFIG_PATH);
    if (FFat.exists(TEMP_PATH)) FFat.remove(TEMP_PATH);
    return false;
  }

  if (hadOldConfig && FFat.exists(BACKUP_PATH)) FFat.remove(BACKUP_PATH);
  return filesMatch("/config.txt", CONFIG_PATH);
}

bool StorageManager::writeInternalConfig(const String &contents) {
  if (!fatMounted) return false;
  if (contents.length() == 0 || contents.length() > MAX_CONFIG_BYTES) return false;

  if (FFat.exists(TEMP_PATH) && !FFat.remove(TEMP_PATH)) return false;

  File target = FFat.open(TEMP_PATH, FILE_WRITE);
  if (!target || target.isDirectory()) {
    if (target) target.close();
    if (FFat.exists(TEMP_PATH)) FFat.remove(TEMP_PATH);
    return false;
  }

  const size_t written = target.print(contents);
  target.flush();
  target.close();

  String verifyText;
  if (written != contents.length() || !readTextFile(FFat, TEMP_PATH, verifyText) || verifyText != contents) {
    FFat.remove(TEMP_PATH);
    return false;
  }

  // Recover an interrupted previous replacement if its backup is the only copy.
  if (FFat.exists(BACKUP_PATH) && !FFat.exists(CONFIG_PATH)) {
    if (!FFat.rename(BACKUP_PATH, CONFIG_PATH)) return false;
  }

  if (FFat.exists(BACKUP_PATH) && !FFat.remove(BACKUP_PATH)) {
    FFat.remove(TEMP_PATH);
    return false;
  }

  const bool hadOldConfig = FFat.exists(CONFIG_PATH);
  if (hadOldConfig && !FFat.rename(CONFIG_PATH, BACKUP_PATH)) {
    FFat.remove(TEMP_PATH);
    return false;
  }

  if (!FFat.rename(TEMP_PATH, CONFIG_PATH)) {
    if (hadOldConfig) FFat.rename(BACKUP_PATH, CONFIG_PATH);
    if (FFat.exists(TEMP_PATH)) FFat.remove(TEMP_PATH);
    return false;
  }

  if (hadOldConfig && FFat.exists(BACKUP_PATH)) FFat.remove(BACKUP_PATH);

  String finalText;
  return readTextFile(FFat, CONFIG_PATH, finalText) && finalText == contents;
}

void StorageManager::endInternal() {
  if (fatMounted) FFat.end();
  fatMounted = false;
}

bool StorageManager::internalMounted() {
  return fatMounted;
}
