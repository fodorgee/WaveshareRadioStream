#include "IniParser.h"

namespace {
String lowerCopy(String value) {
  value.toLowerCase();
  return value;
}

bool startsWithHttpUrl(const String &url) {
  return url.startsWith("http://") || url.startsWith("https://");
}

bool containsWhitespace(const String &value) {
  for (size_t i = 0; i < value.length(); ++i) {
    if (value[i] == ' ' || value[i] == '\t' || value[i] == '\r' || value[i] == '\n') {
      return true;
    }
  }
  return false;
}

int stationNumberFromKey(const String &key) {
  // Expected key form: stationN_url, where N is a decimal number.
  if (!key.startsWith("station") || !key.endsWith("_url")) {
    return -1;
  }

  String digits = key.substring(7, key.length() - 4);
  if (digits.length() == 0) {
    return -1;
  }

  for (size_t i = 0; i < digits.length(); ++i) {
    if (digits[i] < '0' || digits[i] > '9') {
      return -1;
    }
  }

  return digits.toInt();
}

void stripUtf8Bom(String &value) {
  if (value.length() >= 3 &&
      (uint8_t)value[0] == 0xEF &&
      (uint8_t)value[1] == 0xBB &&
      (uint8_t)value[2] == 0xBF) {
    value.remove(0, 3);
  }
}
}

bool IniParser::parse(const String &contents, RadioConfig &config, String &error) {
  config = RadioConfig();
  error = "";

  bool wifiSectionSeen = false;
  bool stationsSectionSeen = false;
  bool ssidSeen = false;
  bool passwordSeen = false;
  bool stationSeen[MAX_STATIONS] = { false };
  String section;

  size_t lineStart = 0;
  unsigned int lineNumber = 0;
  while (lineStart <= contents.length()) {
    int newline = contents.indexOf('\n', lineStart);
    size_t lineEnd = (newline < 0) ? contents.length() : (size_t)newline;

    String line = contents.substring(lineStart, lineEnd);
    ++lineNumber;
    if (line.endsWith("\r")) {
      line.remove(line.length() - 1);
    }
    if (lineNumber == 1) {
      stripUtf8Bom(line);
    }

    line.trim();
    lineStart = (newline < 0) ? contents.length() + 1 : lineEnd + 1;

    if (line.length() == 0 || line.startsWith("#") || line.startsWith(";")) {
      continue;
    }

    if (line[0] == '[') {
      if (line.length() < 3 || line[line.length() - 1] != ']') {
        error = "Malformed section header on line " + String(lineNumber);
        return false;
      }
      section = lowerCopy(line.substring(1, line.length() - 1));
      section.trim();
      if (section.length() == 0) {
        error = "Empty section name on line " + String(lineNumber);
        return false;
      }
      if (section == "wifi") wifiSectionSeen = true;
      if (section == "stations") stationsSectionSeen = true;
      continue;
    }

    int equals = line.indexOf('=');
    if (equals <= 0 || section.length() == 0) {
      error = "Expected key=value inside a section on line " + String(lineNumber);
      return false;
    }

    String key = lowerCopy(line.substring(0, equals));
    String value = line.substring(equals + 1);
    key.trim();
    value.trim();

    if (key.length() == 0) {
      error = "Empty key on line " + String(lineNumber);
      return false;
    }

    if (section == "wifi") {
      if (key == "ssid_1") {
        if (ssidSeen) {
          error = "Duplicate SSID_1 entry";
          return false;
        }
        ssidSeen = true;
        config.ssid = value;
      } else if (key == "ssid_1_pass") {
        if (passwordSeen) {
          error = "Duplicate SSID_1_PASS entry";
          return false;
        }
        passwordSeen = true;
        config.password = value;
      }
    } else if (section == "stations") {
      int stationNumber = stationNumberFromKey(key);
      if (stationNumber >= 1 && stationNumber <= MAX_STATIONS) {
        const uint8_t index = (uint8_t)(stationNumber - 1);
        if (stationSeen[index]) {
          error = "Duplicate station" + String(stationNumber) + "_url entry";
          return false;
        }
        stationSeen[index] = true;

        // Accept the literal URL and a backslash-escaped colon for compatibility
        // with files that were copied from escaped text examples.
        if (value.startsWith("https\\://")) value.replace("https\\://", "https://");
        if (value.startsWith("http\\://")) value.replace("http\\://", "http://");
        config.stations[index] = value;
      }
    }
  }

  if (!wifiSectionSeen) {
    error = "Missing [wifi] section";
    return false;
  }
  if (!stationsSectionSeen) {
    error = "Missing [stations] section";
    return false;
  }
  if (!ssidSeen || config.ssid.length() == 0) {
    error = "Missing or empty SSID_1";
    return false;
  }
  if (config.ssid.length() > 32) {
    error = "SSID_1 exceeds the 32-character Wi-Fi limit";
    return false;
  }
  if (!passwordSeen || config.password.length() == 0 || config.password.length() > 64) {
    error = "SSID_1_PASS must contain 1..64 characters";
    return false;
  }

  config.stationCount = 0;
  for (uint8_t i = 0; i < MAX_STATIONS; ++i) {
    if (!stationSeen[i]) continue;
    const String &url = config.stations[i];
    if (!startsWithHttpUrl(url) || containsWhitespace(url)) {
      error = "Invalid URL for station" + String(i + 1);
      return false;
    }
    ++config.stationCount;
  }

  if (config.stationCount == 0) {
    error = "No stationN_url entries found in [stations]";
    return false;
  }

  // Compact stations in numeric order. Gaps in station numbering are allowed.
  String compacted[MAX_STATIONS];
  uint8_t outputIndex = 0;
  for (uint8_t i = 0; i < MAX_STATIONS; ++i) {
    if (stationSeen[i]) compacted[outputIndex++] = config.stations[i];
  }
  for (uint8_t i = 0; i < outputIndex; ++i) config.stations[i] = compacted[i];

  return true;
}
