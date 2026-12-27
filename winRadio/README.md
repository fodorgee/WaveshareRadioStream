# ESP32-S3 Web Radio

Web radio firmware for the Waveshare ESP32-S3 Touch LCD 1.54 board. The device streams internet radio stations over Wi-Fi, shows status on the built-in LCD, reads station configuration from an SD card, and is optimized for battery operation.

## For Users

### What It Does

- Plays internet radio streams over Wi-Fi.
- Shows station, playback, Wi-Fi, volume, and battery information on the LCD.
- Loads radio stations from `config.txt` on the SD card.
- Supports up to 8 saved stations.
- Saves the last volume setting inside the ESP32, so it is restored after power-on.
- Reads Wi-Fi credentials and station URLs from an INI-style `config.txt` at boot.
- Copies a valid SD-card configuration byte-for-byte into internal flash storage.
- Exposes the internal `ffat` partition as USB mass storage after boot.
- Supports battery use with the board's hardware PWR button.

### Configuration Setup

Create `config.txt` in the root directory of the SD card. The format is INI-style:

```ini
[wifi]
SSID_1=goodssid1
SSID_1_PASS=password1

## Comments and blank lines are retained in the original file.
[stations]
station1_url=https://first-radio-stream-url
station2_url=https://second-radio-stream-url
station3_url=https://third-radio-stream-url
station4_url=https://fourth-radio-stream-url
station5_url=https://fifth-radio-stream-url
station6_url=https://sixth-radio-stream-url
station7_url=https://seventh-radio-stream-url
station8_url=https://eighth-radio-stream-url
```

Rules:

- `[wifi]` must contain `SSID_1` and `SSID_1_PASS`.
- `[stations]` must contain at least one `stationN_url` entry, where N is 1 through 8.
- URLs must use `http://` or `https://` and must not contain whitespace.
- Blank lines and full-line `#` or `;` comments are ignored while parsing.
- Unknown sections and keys are ignored by the parser.
- The original file is copied byte-for-byte; comments, blank lines, unknown keys, and line endings are not rewritten.
- The existing station limit remains 8.

### Boot-Time Configuration Selection

The firmware reads `config.txt` once during boot:

1. If an SD card contains a valid INI configuration, that exact file is copied to the internal `ffat` filesystem and used for startup.
2. If the SD card is absent, its file is missing, or its file is malformed, a valid internal `/config.txt` is used instead.
3. If neither source contains a valid configuration, a diagnostic is shown in the song-title bar.
4. SD fallback warnings are shown for 10 seconds. Fatal configuration errors remain visible.

The firmware loads the parsed settings into RAM and then unmounts FFat before enabling USB MSC. The computer can then edit the internal USB drive while the radio is running. Changes to `config.txt` are not read or applied until the next reboot. Safely eject the USB drive before disconnecting it or rebooting the radio.

The firmware does not automatically format the `ffat` partition if it cannot mount it. This protects existing data. If the internal drive has never been formatted, format it from the host computer first, then reboot with a valid SD-card configuration so the firmware can copy `config.txt` into it.

### Button Guide

| Button | GPIO | Action |
| --- | ---: | --- |
| PWR | 5 | Press to power on. Long press while running to shut down. |
| Station | 0 | Single click: next station. Double click: previous station. |
| Volume | 4 | Single click: volume up. Double click: volume down. |

Station selection wraps around in both directions. If you are on the last station and click next, it goes to the first station. If you are on the first station and double click, it goes to the last station.

Volume does not wrap around. It stops at the minimum and maximum levels.

Important: GPIO0 is also the ESP32 boot button. Do not hold the station button while powering on or resetting the board.

### Battery Use

Use the physical PWR button to start the device from battery. During startup, the firmware enables `BAT_EN` on GPIO2 so the board remains powered after releasing the PWR button.

To shut down, long press the PWR button. The firmware saves the current volume, waits for the PWR button to be released, arms GPIO5 as a wake source for external-power fallback, releases `BAT_EN`, and enters deep sleep.

## For Developers

### Project Layout

```text
winRadio.ino        Main Arduino sketch
ConfigManager.*     Boot-time SD/internal configuration selection
IniParser.*         INI parser and validation
StorageManager.*    SD_MMC and FFat file operations
Diagnostics.*       Song-title-bar diagnostics and timeout handling
UsbStorage.*        TinyUSB CDC + wear-levelled FFat MSC
es8311.cpp/.h       Local ES8311 audio codec driver
es8311_reg.h        ES8311 register definitions
NotoSansBold15.h    Display font
data/1.mp3          Bundled audio asset
```

### Target Hardware

- Board: Waveshare ESP32-S3 Touch LCD 1.54
- Arduino board selection: `ESP32S3 Dev Module`
- Flash size: `16 MB (128Mb)`
- Partition scheme: `16M Flash (3MB APP/9.9MB FATFS)`

Compile example:

```powershell
arduino-cli compile --fqbn "esp32:esp32:esp32s3:FlashSize=16M,PartitionScheme=app3M_fat9M_16MB" .
```

Arduino IDE USB settings for this composite build:

- USB Mode: **USB-OTG (TinyUSB)**
- USB CDC On Boot: **Disabled**
- USB MSC On Boot: **Disabled**
- USB DFU On Boot: **Disabled**
- Keep the existing 16 MB / 3 MB app / FFat partition scheme.


### Main Features

- SD card configuration through `SD_MMC`.
- Wi-Fi connection through `WiFiMulti`.
- Audio streaming through `Audio`.
- LCD rendering through `Arduino_GFX` and `LovyanGFX` sprites.
- ES8311 codec initialization through the local driver.
- Button handling through `OneButton`.
- Persistent volume storage through ESP32 `Preferences`.
- Boot-time INI configuration selection and byte-for-byte SD-to-FFat copy.
- USB CDC + USB MSC composite device; the internal FFat partition is exposed through wear levelling.
- Battery hold control through GPIO2 / `BAT_EN_PIN`.

### Key Pin Assignments

| Function | GPIO |
| --- | ---: |
| PWR button / wake source | 5 |
| Station button / BOOT button | 0 |
| Volume button | 4 |
| BAT_EN | 2 |
| PA control | 7 |
| LCD backlight | 46 |
| I2C SDA / SCL | 42 / 41 |
| I2S MCLK / BCLK / DOUT / LRC | 8 / 9 / 12 / 10 |
| SD_MMC CLK / CMD / D0 / D1 / D2 / D3 | 16 / 15 / 17 / 18 / 13 / 14 |

### Configuration Behavior

Configuration is parsed only once during `setup()`. The firmware never rereads `config.txt` while running. `ConfigManager` unmounts FFat after loading/copying the configuration; `UsbStorage` then mounts the same partition through the wear-levelling API for USB MSC. The host and firmware therefore do not access the FAT filesystem simultaneously.

The `ffat` partition is expected to exist in the selected partition scheme (the supplied partition probe found a partition named `ffat`). Formatting is deliberately not automatic: `FFat.begin(false, ...)` is used to avoid erasing existing user data if mounting fails.

The USB MSC callback uses the wear-levelling logical sector size and performs read/modify/erase/write for partial host writes. This is necessary because wear-levelling writes require the affected logical sector to be erased first.

### Power Handling

GPIO5 is treated as the real power button. A long press calls the shutdown path through `attachLongPressStart`.

The shutdown path:

1. Guards against duplicate shutdown calls.
2. Saves the current volume.
3. Turns off the power amplifier and LCD backlight.
4. Waits until GPIO5 is released.
5. Enables `esp_sleep_enable_ext0_wakeup(GPIO_NUM_5, 0)`.
6. Releases GPIO2 / `BAT_EN_PIN`.
7. Enters deep sleep.

Waiting for GPIO5 to be released prevents the shutdown long press from immediately waking the ESP32 again.
