#include "Arduino.h"
#include "OneButton.h"
#include "WiFiMulti.h"
#include "Audio.h"
#include "SD_MMC.h"
#include "FS.h"
#include "Preferences.h"
#include <Arduino_GFX_Library.h>
#include <LovyanGFX.hpp> 
#include "es8311.h"
#include "esp_check.h"
#include "Wire.h"
#include "NotoSansBold15.h"

#define PA_CTRL 7
#define I2S_MCLK 8
#define I2S_BCLK 9
#define I2S_DOUT 12
#define I2S_LRC 10

#define I2C_SDA 42
#define I2C_SCL 41

#define EXAMPLE_SAMPLE_RATE (16000)
#define EXAMPLE_MCLK_MULTIPLE (256)  // If not using 24-bit data width, 256 should be enough
#define EXAMPLE_MCLK_FREQ_HZ (EXAMPLE_SAMPLE_RATE * EXAMPLE_MCLK_MULTIPLE)
#define EXAMPLE_VOICE_VOLUME (75)
#define POWER_BUTTON_PIN 5
#define STATION_BUTTON_PIN 0
#define VOLUME_BUTTON_PIN 4
#define BAT_EN_PIN 2
#define BUTTON_DEBOUNCE_MS 35
#define BUTTON_CLICK_MS 300
#define POWER_RELEASE_POLL_MS 10
#define POWER_RELEASE_LOG_MS 1000
#define MIN_VOLUME 1
#define MAX_VOLUME 10
#define DEFAULT_VOLUME 3
#define MIN_AUDIO_VOLUME 4
#define MAX_AUDIO_VOLUME 21
#define VOLUME_PREF_NAMESPACE "winradio"
#define VOLUME_PREF_KEY "volume"
#define WIFI_PREF_NAMESPACE "winradio"
#define WIFI_PASSWORD_PREF_KEY "wifi_pass"
#define MAX_WIFI_PASSWORD_LENGTH 64
#define CONFIG_TMP_PATH "/config.tmp"
#define CONFIG_BAK_PATH "/config.bak"

LGFX_Sprite sprite; 
LGFX_Sprite sprite2; 

String curStation="";
String songPlaying="";
long bitrate=0;
bool connected=false;
int songposition=-220;
float voltage=4.20;
int batLevel=0;

Audio audio;
WiFiMulti wifiMulti;
OneButton powerButton(POWER_BUTTON_PIN, true);
OneButton stationButton(STATION_BUTTON_PIN, true);
OneButton volumeButton(VOLUME_BUTTON_PIN, true);
String ssid = "";
String password = "";

bool canDraw=0;
int rssi=0;
bool shutdownInProgress = false;

int clk = 16;
int cmd = 15;
int d0 = 17;
int d1 = 18;
int d2 = 13;
int d3 = 14;


int chosen=0; //current station
int volume=DEFAULT_VOLUME;
int lastSavedVolume=-1;
String letters[3]={"A","K","H"};

unsigned short grays[18];
unsigned short gray;
unsigned short light;

int g[14]={0};  //graph

#define MAX_STATIONS 8
#define CONFIG_PATH "/config.txt"

String stations[MAX_STATIONS];
int stationCount = 0;
bool configLoaded = false;


#define GFX_BL 46
Arduino_DataBus* bus = new Arduino_ESP32SPI(45 /* DC */, 21 /* CS */, 38 /* SCK */, 39 /* MOSI */, -1 /* MISO */);
Arduino_GFX* gfx = new Arduino_ST7789(
bus, 40 /* RST */, 0 /* rotation */, true, 240, 240);                

void holdBatteryPowerOn() {
  gpio_hold_dis((gpio_num_t)BAT_EN_PIN);
  pinMode(BAT_EN_PIN, OUTPUT);
  digitalWrite(BAT_EN_PIN, HIGH);
  gpio_hold_en((gpio_num_t)BAT_EN_PIN);
}

void releaseBatteryPower() {
  gpio_hold_dis((gpio_num_t)BAT_EN_PIN);
  pinMode(BAT_EN_PIN, OUTPUT);
  digitalWrite(BAT_EN_PIN, LOW);
}

void waitForPowerButtonRelease() {
  if (digitalRead(POWER_BUTTON_PIN) != LOW) {
    return;
  }

  Serial.println("[PWR] Waiting for PWR button release before enabling wake");
  uint32_t lastLog = millis();

  while (digitalRead(POWER_BUTTON_PIN) == LOW) {
    uint32_t now = millis();
    if (now - lastLog >= POWER_RELEASE_LOG_MS) {
      Serial.println("[PWR] Still waiting for PWR button release");
      lastLog = now;
    }
    delay(POWER_RELEASE_POLL_MS);
  }

  delay(BUTTON_DEBOUNCE_MS);
  Serial.println("[PWR] PWR button released");
}

static esp_err_t es8311_codec_init(void) {

  es8311_handle_t es_handle = es8311_create(I2C_NUM_0, ES8311_ADDRRES_0);
  ESP_RETURN_ON_FALSE(es_handle, ESP_FAIL, TAG, "es8311 create failed");
  const es8311_clock_config_t es_clk = {
    .mclk_inverted = false,
    .sclk_inverted = false,
    .mclk_from_mclk_pin = true,
    .mclk_frequency = EXAMPLE_MCLK_FREQ_HZ,
    .sample_frequency = EXAMPLE_SAMPLE_RATE
  };

  ESP_ERROR_CHECK(es8311_init(es_handle, &es_clk, ES8311_RESOLUTION_16, ES8311_RESOLUTION_16));
  ESP_RETURN_ON_ERROR(es8311_sample_frequency_config(es_handle, EXAMPLE_SAMPLE_RATE * EXAMPLE_MCLK_MULTIPLE, EXAMPLE_SAMPLE_RATE), TAG, "set es8311 sample frequency failed");
  ESP_RETURN_ON_ERROR(es8311_voice_volume_set(es_handle, EXAMPLE_VOICE_VOLUME, NULL), TAG, "set es8311 volume failed");
  ESP_RETURN_ON_ERROR(es8311_microphone_config(es_handle, false), TAG, "set es8311 microphone failed");

  return ESP_OK;
}

String readConfigLine(File &file) {
  String line = file.readStringUntil('\n');
  if (line.endsWith("\r")) {
    line.remove(line.length() - 1);
  }
  return line;
}

void stripUtf8Bom(String &line) {
  if (line.length() >= 3 &&
      (uint8_t)line[0] == 0xEF &&
      (uint8_t)line[1] == 0xBB &&
      (uint8_t)line[2] == 0xBF) {
    line.remove(0, 3);
  }
}

void printSdCardType(uint8_t cardType) {
  Serial.print("[SD] Card Type: ");
  if (cardType == CARD_MMC) {
    Serial.println("MMC");
  } else if (cardType == CARD_SD) {
    Serial.println("SDSC");
  } else if (cardType == CARD_SDHC) {
    Serial.println("SDHC");
  } else {
    Serial.println("UNKNOWN");
  }
}

bool mountSdCard() {
  Serial.println("[SD] Setting SD_MMC pins");
  if (!SD_MMC.setPins(clk, cmd, d0, d1, d2, d3)) {
    Serial.println("[SD] Pin change failed!");
    return false;
  }

  Serial.println("[SD] Mounting card");
  if (!SD_MMC.begin()) {
    Serial.println("[SD] Card mount failed");
    return false;
  }

  uint8_t cardType = SD_MMC.cardType();
  if (cardType == CARD_NONE) {
    Serial.println("[SD] No SD_MMC card attached");
    return false;
  }

  printSdCardType(cardType);
  Serial.printf("[SD] Card Size: %lluMB\n", SD_MMC.cardSize() / (1024 * 1024));
  Serial.printf("[SD] Total space: %lluMB\n", SD_MMC.totalBytes() / (1024 * 1024));
  Serial.printf("[SD] Used space: %lluMB\n", SD_MMC.usedBytes() / (1024 * 1024));
  return true;
}

bool isValidWifiPassword(const String &wifiPassword) {
  return wifiPassword.length() >= 1 && wifiPassword.length() <= MAX_WIFI_PASSWORD_LENGTH;
}

bool loadWifiPasswordFromNvs(String &storedPassword) {
  storedPassword = "";

  Preferences preferences;
  if (!preferences.begin(WIFI_PREF_NAMESPACE, true)) {
    Serial.println("[NVS] Failed to open WiFi preferences for reading");
    return false;
  }

  if (!preferences.isKey(WIFI_PASSWORD_PREF_KEY)) {
    preferences.end();
    Serial.println("[NVS] No saved WiFi password");
    return false;
  }

  storedPassword = preferences.getString(WIFI_PASSWORD_PREF_KEY, "");
  preferences.end();

  if (!isValidWifiPassword(storedPassword)) {
    Serial.printf("[NVS] Ignoring invalid saved WiFi password length %u\n", storedPassword.length());
    storedPassword = "";
    return false;
  }

  Serial.printf("[NVS] Loaded WiFi password, length %u\n", storedPassword.length());
  return true;
}

bool saveWifiPasswordToNvs(const String &newPassword) {
  if (!isValidWifiPassword(newPassword)) {
    Serial.printf("[NVS] Refusing to save invalid WiFi password length %u\n", newPassword.length());
    return false;
  }

  Preferences preferences;
  if (!preferences.begin(WIFI_PREF_NAMESPACE, false)) {
    Serial.println("[NVS] Failed to open WiFi preferences for writing");
    return false;
  }

  size_t written = preferences.putString(WIFI_PASSWORD_PREF_KEY, newPassword);
  preferences.end();

  if (written == 0) {
    Serial.println("[NVS] Failed to save WiFi password");
    return false;
  }

  String verifiedPassword = "";
  if (!loadWifiPasswordFromNvs(verifiedPassword) || verifiedPassword != newPassword) {
    Serial.println("[NVS] WiFi password verification failed after save");
    return false;
  }

  Serial.printf("[NVS] Saved WiFi password, length %u\n", newPassword.length());
  return true;
}

bool writeConfigLine(File &file, const String &line) {
  if (line.length() > 0 && file.print(line) != line.length()) {
    return false;
  }
  return file.print('\n') == 1;
}

bool verifyPasswordLineIsEmpty(const char *path) {
  File file = SD_MMC.open(path, FILE_READ);
  if (!file || file.isDirectory()) {
    if (file) file.close();
    return false;
  }

  readConfigLine(file);
  String passwordLine = readConfigLine(file);
  file.close();

  return passwordLine.length() == 0;
}

bool rewriteConfigWithEmptyPasswordLine() {
  Serial.println("[CFG] Clearing WiFi password line from SD config");

  if (SD_MMC.exists(CONFIG_TMP_PATH) && !SD_MMC.remove(CONFIG_TMP_PATH)) {
    Serial.printf("[CFG] Failed to remove stale temp file %s\n", CONFIG_TMP_PATH);
    return false;
  }

  File source = SD_MMC.open(CONFIG_PATH, FILE_READ);
  if (!source || source.isDirectory()) {
    if (source) source.close();
    Serial.printf("[CFG] Failed to reopen %s for password clearing\n", CONFIG_PATH);
    return false;
  }

  File target = SD_MMC.open(CONFIG_TMP_PATH, FILE_WRITE);
  if (!target) {
    source.close();
    Serial.printf("[CFG] Failed to open %s for writing\n", CONFIG_TMP_PATH);
    return false;
  }

  bool writeOk = true;
  int lineNumber = 1;
  while (source.available()) {
    String line = readConfigLine(source);
    if (lineNumber == 2) {
      line = "";
    }

    if (!writeConfigLine(target, line)) {
      writeOk = false;
      break;
    }
    lineNumber++;
  }

  if (lineNumber == 2 && !writeConfigLine(target, "")) {
    writeOk = false;
  }

  target.flush();
  target.close();
  source.close();

  if (!writeOk) {
    Serial.printf("[CFG] Failed while writing %s\n", CONFIG_TMP_PATH);
    SD_MMC.remove(CONFIG_TMP_PATH);
    return false;
  }

  if (!verifyPasswordLineIsEmpty(CONFIG_TMP_PATH)) {
    Serial.printf("[CFG] Verification failed: %s does not have an empty password line\n", CONFIG_TMP_PATH);
    SD_MMC.remove(CONFIG_TMP_PATH);
    return false;
  }

  if (SD_MMC.exists(CONFIG_BAK_PATH) && !SD_MMC.remove(CONFIG_BAK_PATH)) {
    Serial.printf("[CFG] Failed to remove stale backup file %s\n", CONFIG_BAK_PATH);
    SD_MMC.remove(CONFIG_TMP_PATH);
    return false;
  }

  if (!SD_MMC.rename(CONFIG_PATH, CONFIG_BAK_PATH)) {
    Serial.printf("[CFG] Failed to back up %s\n", CONFIG_PATH);
    SD_MMC.remove(CONFIG_TMP_PATH);
    return false;
  }

  if (!SD_MMC.rename(CONFIG_TMP_PATH, CONFIG_PATH)) {
    Serial.printf("[CFG] Failed to install cleared config file %s\n", CONFIG_PATH);
    if (SD_MMC.rename(CONFIG_BAK_PATH, CONFIG_PATH)) {
      Serial.println("[CFG] Restored original config file");
    } else {
      Serial.printf("[CFG] CRITICAL: restore failed, backup remains at %s\n", CONFIG_BAK_PATH);
    }
    return false;
  }

  if (SD_MMC.exists(CONFIG_BAK_PATH) && !SD_MMC.remove(CONFIG_BAK_PATH)) {
    Serial.printf("[CFG] Warning: failed to remove backup %s\n", CONFIG_BAK_PATH);
  }

  Serial.println("[CFG] SD password line cleared successfully");
  return true;
}

bool resolveWifiPassword(const String &sdPassword, bool &clearSdPassword) {
  clearSdPassword = false;
  password = "";

  if (sdPassword.length() > 0) {
    Serial.printf("[CFG] SD WiFi password line is present, length %u\n", sdPassword.length());
    if (!isValidWifiPassword(sdPassword)) {
      Serial.printf("[CFG] SD WiFi password length must be 1..%d characters; not using SD password\n", MAX_WIFI_PASSWORD_LENGTH);
      return loadWifiPasswordFromNvs(password);
    }

    password = sdPassword;
    if (saveWifiPasswordToNvs(sdPassword)) {
      clearSdPassword = true;
    } else {
      Serial.println("[CFG] WiFi password was not saved; SD password line will be left untouched");
    }
    return true;
  }

  Serial.println("[CFG] SD WiFi password line is empty; loading password from ESP NVS");
  return loadWifiPasswordFromNvs(password);
}

bool loadConfigFromSd() {
  stationCount = 0;
  ssid = "";
  password = "";

  Serial.println("[CFG] Loading SD card configuration");
  if (!mountSdCard()) {
    Serial.println("[CFG] SD card initialization failed");
    return false;
  }

  Serial.printf("[CFG] Opening %s\n", CONFIG_PATH);
  File configFile = SD_MMC.open(CONFIG_PATH, FILE_READ);
  if (!configFile) {
    Serial.printf("[CFG] Failed to open %s for reading\n", CONFIG_PATH);
    return false;
  }

  if (configFile.isDirectory()) {
    Serial.printf("[CFG] %s is a directory, not a file\n", CONFIG_PATH);
    configFile.close();
    return false;
  }

  Serial.printf("[CFG] File size: %u bytes\n", (unsigned int)configFile.size());

  ssid = readConfigLine(configFile);
  stripUtf8Bom(ssid);
  String sdPassword = readConfigLine(configFile);
  bool clearSdPassword = false;
  bool passwordAvailable = resolveWifiPassword(sdPassword, clearSdPassword);

  Serial.println("[CFG] Parsed WiFi credentials");
  Serial.printf("[CFG] SSID: %s\n", ssid.c_str());
  Serial.printf("[CFG] Password available: %s\n", passwordAvailable ? "yes" : "no");

  int configLine = 3;
  int ignoredStations = 0;
  while (configFile.available()) {
    String stationUrl = readConfigLine(configFile);
    stationUrl.trim();

    if (stationUrl.length() == 0) {
      Serial.printf("[CFG] Line %d empty, skipped\n", configLine);
    } else if (stationCount < MAX_STATIONS) {
      stations[stationCount] = stationUrl;
      Serial.printf("[CFG] Station %d: %s\n", stationCount + 1, stations[stationCount].c_str());
      stationCount++;
    } else {
      ignoredStations++;
      Serial.printf("[CFG] Line %d ignored, station limit is %d\n", configLine, MAX_STATIONS);
    }

    configLine++;
  }

  configFile.close();

  if (clearSdPassword && !rewriteConfigWithEmptyPasswordLine()) {
    Serial.println("[CFG] Password remains on SD because clearing failed");
  }

  Serial.printf("[CFG] Loaded %d station(s), ignored %d extra station line(s)\n", stationCount, ignoredStations);

  if (ssid.length() == 0) {
    Serial.println("[CFG] SSID is empty");
    return false;
  }

  if (!passwordAvailable) {
    Serial.println("[CFG] WiFi password is not available");
    return false;
  }

  if (stationCount == 0) {
    Serial.println("[CFG] No station URLs were loaded");
    return false;
  }

  Serial.println("[CFG] Configuration loaded successfully");
  return true;
}

void connectSelectedStation(const char *action) {
  if (configLoaded && stationCount > 0) {
    Serial.printf("[RADIO] %s station %d: %s\n", action, chosen + 1, stations[chosen].c_str());
    audio.connecttohost(stations[chosen].c_str());
    canDraw=1;
  } else {
    Serial.println("[RADIO] Station change ignored because configuration is not loaded");
  }
}

void selectNextStation() {
  if (!configLoaded || stationCount == 0) {
    connectSelectedStation("Next");
    return;
  }

  chosen++;
  if (chosen >= stationCount) chosen=0;
  connectSelectedStation("Next");
}

void selectPreviousStation() {
  if (!configLoaded || stationCount == 0) {
    connectSelectedStation("Previous");
    return;
  }

  chosen--;
  if (chosen < 0) chosen=stationCount - 1;
  connectSelectedStation("Previous");
}

bool isValidVolume(int value) {
  return value >= MIN_VOLUME && value <= MAX_VOLUME;
}

void normalizeVolume() {
  int safeVolume = constrain(volume, MIN_VOLUME, MAX_VOLUME);
  if (safeVolume != volume) {
    Serial.printf("[VOLUME] Corrected out-of-range level %d to %d\n", volume, safeVolume);
    volume = safeVolume;
  }
}

int audioVolumeValue() {
  normalizeVolume();
  int volumeRange = MAX_VOLUME - MIN_VOLUME;
  if (volumeRange <= 0) {
    return MIN_AUDIO_VOLUME;
  }

  int audioRange = MAX_AUDIO_VOLUME - MIN_AUDIO_VOLUME;
  int audioVolume = MIN_AUDIO_VOLUME + (((volume - MIN_VOLUME) * audioRange) + (volumeRange / 2)) / volumeRange;
  return constrain(audioVolume, MIN_AUDIO_VOLUME, MAX_AUDIO_VOLUME);
}

void applyAudioVolume(const char *reason) {
  int audioVolume = audioVolumeValue();
  audio.setVolume(audioVolume);
  Serial.printf("[VOLUME] %s level %d, audio volume %d\n", reason, volume, audioVolume);
}

bool saveVolumeSetting() {
  normalizeVolume();

  if (volume == lastSavedVolume) {
    Serial.printf("[NVS] Volume level %d already saved\n", volume);
    return true;
  }

  Preferences preferences;
  if (!preferences.begin(VOLUME_PREF_NAMESPACE, false)) {
    Serial.println("[NVS] Failed to open preferences for writing");
    return false;
  }

  size_t written = preferences.putUChar(VOLUME_PREF_KEY, (uint8_t)volume);
  preferences.end();

  if (written == 0) {
    Serial.println("[NVS] Failed to save volume level");
    return false;
  }

  lastSavedVolume = volume;
  Serial.printf("[NVS] Saved volume level %d\n", volume);
  return true;
}

void loadSavedVolumeSetting() {
  volume = DEFAULT_VOLUME;
  lastSavedVolume = -1;

  Preferences preferences;
  if (!preferences.begin(VOLUME_PREF_NAMESPACE, true)) {
    Serial.printf("[NVS] Failed to open preferences, using default volume level %d\n", DEFAULT_VOLUME);
    return;
  }

  if (!preferences.isKey(VOLUME_PREF_KEY)) {
    preferences.end();
    Serial.printf("[NVS] No saved volume, using default level %d\n", DEFAULT_VOLUME);
    return;
  }

  uint8_t savedVolume = preferences.getUChar(VOLUME_PREF_KEY, DEFAULT_VOLUME);
  preferences.end();

  if (!isValidVolume(savedVolume)) {
    Serial.printf("[NVS] Ignoring invalid saved volume level %u, using default level %d\n", savedVolume, DEFAULT_VOLUME);
    volume = DEFAULT_VOLUME;
    saveVolumeSetting();
    return;
  }

  volume = savedVolume;
  lastSavedVolume = volume;
  Serial.printf("[NVS] Loaded saved volume level %d\n", volume);
}

void applyVolume() {
  applyAudioVolume("Set");
  saveVolumeSetting();
  canDraw=1;
}

void increaseVolume() {
  if (volume < MAX_VOLUME) {
    volume++;
    applyVolume();
  } else {
    Serial.printf("[VOLUME] Already at maximum level %d\n", MAX_VOLUME);
  }
}

void decreaseVolume() {
  if (volume > MIN_VOLUME) {
    volume--;
    applyVolume();
  } else {
    Serial.printf("[VOLUME] Already at minimum level %d\n", MIN_VOLUME);
  }
}

void powerOffRadio() {
    if (shutdownInProgress) {
      Serial.println("[PWR] Shutdown already in progress");
      return;
    }

    shutdownInProgress = true;
    Serial.println("[PWR] Long press detected, shutting down");
    saveVolumeSetting();
    digitalWrite(PA_CTRL, LOW);
    analogWrite(GFX_BL, 0);
    waitForPowerButtonRelease();
    esp_sleep_enable_ext0_wakeup(GPIO_NUM_5, 0); // fallback wake source while externally powered
    Serial.println("[PWR] GPIO5 wake armed, releasing battery hold");
    releaseBatteryPower();
    delay(200);
    esp_deep_sleep_start();
}


void setup() {

  holdBatteryPowerOn();
  Serial.begin(115200);
  Serial.printf("[PWR] Battery hold enabled on GPIO%d\n", BAT_EN_PIN);
  Wire.begin(I2C_SDA, I2C_SCL);
  pinMode(POWER_BUTTON_PIN, INPUT_PULLUP); // PWR button / KEY_PWR on GPIO5
  pinMode(STATION_BUTTON_PIN, INPUT_PULLUP); // BOOT / KEY_MINUS on GPIO0
  pinMode(VOLUME_BUTTON_PIN, INPUT_PULLUP); // right button

  powerButton.setDebounceMs(BUTTON_DEBOUNCE_MS);
  powerButton.attachLongPressStart(powerOffRadio);

  stationButton.setDebounceMs(BUTTON_DEBOUNCE_MS);
  stationButton.setClickMs(BUTTON_CLICK_MS);
  stationButton.attachClick(selectNextStation);
  stationButton.attachDoubleClick(selectPreviousStation);

  volumeButton.setDebounceMs(BUTTON_DEBOUNCE_MS);
  volumeButton.setClickMs(BUTTON_CLICK_MS);
  volumeButton.attachClick(increaseVolume);
  volumeButton.attachDoubleClick(decreaseVolume);

  loadSavedVolumeSetting();

  pinMode(PA_CTRL, OUTPUT);
  digitalWrite(PA_CTRL, HIGH);
  es8311_codec_init();

  gfx->begin();
  gfx->fillScreen(RGB565_BLACK);

  analogWrite(GFX_BL,110);   //SCREEN BRIGHTNESS 0-255

  gfx->setCursor(2, 20);
  gfx->setTextSize(2);
  gfx->setTextColor(RGB565_GREEN);
  gfx->println("connecting to WI-FI");

  sprite.setColorDepth(16);     // RGB565
  sprite.createSprite(240, 240); 
  sprite2.createSprite(230, 16); 
  
  sprite.loadFont(NotoSansBold15);

     int co = 214;
    for (int i = 0; i < 18; i++) {
    grays[i] = sprite.color565(co, co, co+40);
    co = co - 13;
    }

  sprite2.setTextColor(grays[0],TFT_BLACK);

  configLoaded = loadConfigFromSd();
  if (!configLoaded) {
    Serial.println("[CFG] Startup will continue without WiFi/audio stream");
    gfx->setTextColor(RGB565_RED);
    gfx->println("config.txt error");
    songPlaying = "SD CONFIG ERROR";
  }

  WiFi.mode(WIFI_STA);
  if (configLoaded) {
    Serial.println("[WIFI] Adding configured access point");
    wifiMulti.addAP(ssid.c_str(), password.c_str());
    wifiMulti.run();
    if (WiFi.status() != WL_CONNECTED) {
      Serial.println("[WIFI] First connection attempt failed, retrying");
      WiFi.disconnect(true);
      wifiMulti.run();
    }
    Serial.printf("[WIFI] Status: %d\n", WiFi.status());
  } else {
    Serial.println("[WIFI] Skipped because configuration is not loaded");
  }

  audio.setPinout(I2S_BCLK, I2S_LRC, I2S_DOUT, I2S_MCLK);
  applyAudioVolume("Startup");
  if (configLoaded && stationCount > 0) {
    Serial.printf("[RADIO] Connecting to station 1: %s\n", stations[0].c_str());
    audio.connecttohost(stations[0].c_str());
    applyAudioVolume("After stream connect");
  } else {
    Serial.println("[RADIO] Audio host connection skipped");
  }
}

void draw2()
{

sprite.drawString("Hello",20,20,2);

gray=grays[16];
        light=grays[12];
        sprite.fillRect(0,0,240,240,gray);
        
        //stations frame
        sprite.fillRect(4,20,150,172,BLACK);
        sprite.drawRect(4,20,150,172,light);

        // time and grapg frame
        sprite.fillRect(160,20,74,60,BLACK);
        sprite.drawRect(160,20,74,60,light);
        sprite.fillRect(174,24,5,10,TFT_RED);
        sprite.fillRect(174,37,5,10,TFT_GREEN);
       

        //battery
          sprite.drawRect(210,36,17,10,TFT_GREEN);
          sprite.fillRect(212,38,batLevel,6,TFT_GREEN); //bat lvl
          sprite.fillRect(227,39,2,4,TFT_GREEN);

        //bitrate
        sprite.fillRect(160,176,74,16,BLACK);
        sprite.drawRect(160,176,74,16,light);

           //volume bar
        sprite.fillRoundRect(160,140,74,3,2,YELLOW);
        int displayVolume = constrain(volume, MIN_VOLUME, MAX_VOLUME);
        int volumeKnobX = 160 + ((displayVolume - MIN_VOLUME) * 60) / (MAX_VOLUME - MIN_VOLUME);
        sprite.fillRoundRect(volumeKnobX,137,14,8,2,grays[2]);
        sprite.fillRoundRect(volumeKnobX+3,139,8,4,2,grays[10]);

         //songplaying frame
        sprite.fillRect(4,212,232,18,BLACK);
        sprite.drawRect(4,212,232,18,light);

        sprite.fillRect(149,20,5,172,grays[11]);

        int sliderPos=12;
        sprite.fillRect(149,sliderPos+8,5,20,grays[2]);
        sprite.fillRect(151,sliderPos+12,1,12,grays[16]);

        sprite.fillRect(4,7,150,3,ORANGE);
       
        sprite.fillRect(190,5,45,3,ORANGE);
        sprite.fillRect(160,194,74,1,ORANGE);
        sprite.fillRect(190,11,45,3,grays[6]);
        
       

        //frame top and bot
        sprite.drawRect(0,0,239,239,light);
        sprite.fillRect(5,234,230,2,grays[13]);
        

       sprite.setTextColor(grays[1],gray);
       sprite.drawString(" STATIONS ",42,2,2);
       sprite.drawString("WEB",160,2,2);

        //station list
        if(stationCount == 0) {
        sprite.setTextColor(TFT_RED,TFT_BLACK);
        sprite.drawString("NO STATIONS",10,26,2);
        }
        for(int i=0;i<stationCount;i++)
        {
        if(i==chosen) sprite.setTextColor(TFT_GREEN,TFT_BLACK); else  sprite.setTextColor(TFT_DARKGREEN,TFT_BLACK);
        sprite.drawString(stations[i].substring(0,20),10,26+(i*19),2);
        }

        sprite.setTextColor(grays[0],gray);
        sprite.drawString("INTERNET",160,86); 
        sprite.setTextColor(TFT_RED,gray);
        sprite.drawString("RADIO",160,102); 

        sprite.setTextColor(grays[6],gray);
        sprite.drawString("SONG PLAYING",6,200,1); 
        sprite.drawString("VOLUME",160,124,1);
         sprite.setTextColor(grays[10],TFT_BLACK); 
         sprite.drawString("W",165,24,1); 
         sprite.drawString("I",165,34,1); 
         sprite.drawString("F",165,44,1); 
         sprite.drawString("I",165,54,1); 
         sprite.setTextColor(TFT_GREEN,TFT_BLACK); 
         sprite.drawString("BITRATE "+String(bitrate),164,180,1); 
         sprite.drawString("RSSI:"+String(rssi),183,24,1); 
          sprite.drawString(String(voltage),183,37,1); 
         
         sprite.setTextColor(grays[11],gray); 
         sprite.drawString("BAMBI PROJECTS 2026",122,200,1); 

        //graph
        
        for(int i=0;i<12;i++){  
        if(connected)
        g[i]=random(1,5);
        for(int j=0;j<g[i];j++)
        sprite.fillRect(172+(i*5),71-j*4,4,3,grays[4]);
        }
   

        sprite.setTextColor(grays[16],grays[5]);
        //butons
        for(int i=0;i<3;i++)
        {
          sprite.fillRoundRect(160+(i*26),152,22,18,4,grays[5]);
          sprite.drawString(letters[i],166+(i*26),154); 
        }

   

uint16_t *buf = (uint16_t*)sprite.getBuffer();
int total = 240 * 240;

for (int i = 0; i < total; i++) {
    buf[i] = __builtin_bswap16(buf[i]);
}

gfx->draw16bitRGBBitmap(0, 0, buf, 240, 240);

canDraw=0;
draw3();
}




void draw3()
{
     songposition--;
     if(songposition<-220) songposition=220;
     sprite2.fillSprite(TFT_BLACK);  
     sprite2.drawString(songPlaying,songposition,5);  

    uint16_t *buf2 = (uint16_t*)sprite2.getBuffer();
    int total2 = 230 * 16;

   for (int i = 0; i < total2; i++) {
    buf2[i] = __builtin_bswap16(buf2[i]);
   }

   gfx->draw16bitRGBBitmap(5, 213, buf2, 230, 16);
}

void measureBatt()
{
    uint16_t mv = analogReadMilliVolts(1);  // mV na ADC pinu
    float vbat = (mv / 1000.0) * 3.0;             // stvarni napon baterije

    voltage = vbat;
    char vol_buffer[8];
    sprintf(vol_buffer, "%.2f", voltage);

    // izračun postotka baterije (Li-ion)
    float minV = 3.0;
    float maxV = 4.2;

    float pct = (vbat - minV) / (maxV - minV);
    pct = constrain(pct, 0.0, 1.0);

    batLevel = pct * 13.0;
}

void loop() {



  //measure signal strength
  static unsigned long lastRSSI = 0;
   static unsigned long lastSlide = 0;

if (millis() - lastRSSI > 240) {   // every 240 ms
    lastRSSI = millis();
    rssi = WiFi.RSSI();  // očitaj jačinu signala
    measureBatt();
    canDraw=1;

    if (WiFi.status() == WL_CONNECTED)
    {connected=true;}
    else
    {connected=false;
    songPlaying=configLoaded ? "WIFI NOT CONNECTED" : "SD CONFIG ERROR";}
}

if (millis() - lastSlide > 30) {   // svakih 1 sekundu
    lastSlide = millis();
    draw3();
}

  stationButton.tick();
  volumeButton.tick();
  powerButton.tick();

  vTaskDelay(1);
  audio.loop();

   if(canDraw)
   draw2();

}

// optional
void audio_info(const char *info) {
  Serial.print("info        ");
  Serial.println(info);
}
void audio_id3data(const char *info) {  //id3 metadata
  Serial.print("id3data     ");
  Serial.println(info);
}

void audio_showstation(const char *info) {
  Serial.print("station     ");
  curStation=info;
  canDraw=true;
}
void audio_showstreamtitle(const char *info) {
  Serial.print("streamtitle ");
  Serial.println(info);
  songPlaying=info;
  canDraw=1;
}
void audio_bitrate(const char *info) {
  Serial.print("bitrate     ");
  Serial.println(info);
  bitrate=(String(info).toInt()/1000);
  
}


