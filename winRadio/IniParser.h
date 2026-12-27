#pragma once

#include <Arduino.h>

// Keep the existing radio's station limit unchanged.
#ifndef MAX_STATIONS
#define MAX_STATIONS 9
#endif

#ifndef MAX_WIFI_NETWORKS
#define MAX_WIFI_NETWORKS 5
#endif

// Recognized literal values for an SSID_N_PASS entry, used in place of an
// actual password. See WifiPasswordState below.
#ifndef WIFI_PASSWORD_BLANK_TOKEN
#define WIFI_PASSWORD_BLANK_TOKEN "<blank>"
#endif
#ifndef WIFI_PASSWORD_STORED_TOKEN
#define WIFI_PASSWORD_STORED_TOKEN "<stored>"
#endif

enum class WifiPasswordState : uint8_t {
  PLAINTEXT,  // passwords[i] holds the real password as read from the file
  STORED,     // the file said <stored>; the real password must be loaded from NVS
  BLANK       // the file said <blank>; this network intentionally has no password
};

struct RadioConfig {
  String ssids[MAX_WIFI_NETWORKS];
  String passwords[MAX_WIFI_NETWORKS];
  WifiPasswordState passwordState[MAX_WIFI_NETWORKS] = {};
  uint8_t wifiFileNumber[MAX_WIFI_NETWORKS] = {0};  // original 1-based ssid_N this slot came from
  uint8_t wifiCount = 0;
  String stations[MAX_STATIONS];
  String stationNames[MAX_STATIONS];
  uint8_t stationCount = 0;
  bool useRemoteCfg = false;
  String remoteStationListUrl;
};

class IniParser {
public:
  // Parses a complete INI document without modifying the source text.
  // Unknown sections and keys are accepted and ignored.
  static bool parse(const String &contents, RadioConfig &config, String &error);

  // Rewrites only the value portion of ssid_N_pass lines in the [wifi] section
  // (1-based N) where shouldReplace[N] is true, replacing it with `token`.
  // Every other byte of the document -- comments, spacing, other sections,
  // key casing, line endings -- is preserved untouched. shouldReplace must
  // have MAX_WIFI_NETWORKS + 1 entries; index 0 is unused.
  static void redactWifiPasswords(const String &contents, const bool *shouldReplace, const String &token, String &outContents);

  // Lenient, best-effort extraction of station#_url / station#_url_name
  // entries from an arbitrary document (e.g. a remote station list fetched
  // over HTTP). Unlike parse(), this ignores section headers, comments, and
  // any unrelated content rather than requiring a well-formed [stations]
  // section; a malformed or duplicate individual line is skipped rather than
  // failing the whole document. Returns false only if zero usable stations
  // were found, with a reason in error.
  static bool parseRemoteStations(const String &contents, String stations[MAX_STATIONS], String stationNames[MAX_STATIONS], uint8_t &stationCount, String &error);
};
