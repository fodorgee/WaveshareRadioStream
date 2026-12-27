#include "RemoteStationList.h"

#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClient.h>
#include <WiFiClientSecure.h>

namespace {
// Generous enough for MAX_STATIONS entries with long names, small enough to
// bound memory use if a URL misbehaves or points somewhere unexpected.
const size_t MAX_REMOTE_LIST_BYTES = 16384;
const int32_t CONNECT_TIMEOUT_MS = 8000;
}

bool RemoteStationList::fetch(const String &url, String stations[MAX_STATIONS], String stationNames[MAX_STATIONS], uint8_t &stationCount, String &errorOut) {
  errorOut = "";

  if (url.length() == 0) {
    errorOut = "remote_station_list is empty";
    return false;
  }
  if (WiFi.status() != WL_CONNECTED) {
    errorOut = "Wi-Fi not connected; cannot fetch remote station list";
    return false;
  }

  WiFiClientSecure secureClient;
  WiFiClient plainClient;
  HTTPClient http;
  bool began = false;

  if (url.startsWith("https://")) {
    // No certificate pinning: this is a pragmatic choice for fetching a
    // public plaintext list, not a secrets endpoint. It does mean a MITM
    // could substitute a different list, which is worth knowing even though
    // the worst case is just "wrong stations," not an actual secret leak.
    secureClient.setInsecure();
    began = http.begin(secureClient, url);
  } else if (url.startsWith("http://")) {
    began = http.begin(plainClient, url);
  } else {
    errorOut = "remote_station_list must be an http:// or https:// URL";
    return false;
  }

  if (!began) {
    errorOut = "Could not begin HTTP request for remote station list";
    return false;
  }

  http.setConnectTimeout(CONNECT_TIMEOUT_MS);
  http.setTimeout((uint16_t)CONNECT_TIMEOUT_MS);
  http.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);

  const int httpCode = http.GET();
  if (httpCode != HTTP_CODE_OK) {
    errorOut = "Remote station list HTTP error " + String(httpCode);
    http.end();
    return false;
  }

  const int contentLength = http.getSize();  // -1 if unknown (e.g. chunked)
  if (contentLength > (int)MAX_REMOTE_LIST_BYTES) {
    errorOut = "Remote station list too large (" + String(contentLength) + " bytes)";
    http.end();
    return false;
  }

  String body = http.getString();
  http.end();

  if (body.length() == 0) {
    errorOut = "Remote station list response was empty";
    return false;
  }
  if (body.length() > MAX_REMOTE_LIST_BYTES) {
    errorOut = "Remote station list too large (" + String(body.length()) + " bytes)";
    return false;
  }

  String tempStations[MAX_STATIONS];
  String tempNames[MAX_STATIONS];
  uint8_t tempCount = 0;
  String parseError;
  if (!IniParser::parseRemoteStations(body, tempStations, tempNames, tempCount, parseError)) {
    errorOut = parseError;
    return false;
  }

  for (uint8_t i = 0; i < MAX_STATIONS; ++i) {
    stations[i] = (i < tempCount) ? tempStations[i] : "";
    stationNames[i] = (i < tempCount) ? tempNames[i] : "";
  }
  stationCount = tempCount;
  return true;
}
