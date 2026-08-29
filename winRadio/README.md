# ESP32-S3 Web Radio

Web radio firmware for the Waveshare ESP32-S3 Touch LCD 1.54 board. The device streams internet radio stations over Wi-Fi, shows status on the built-in LCD, reads station configuration from an SD card, and is optimized for battery operation.

## For Users

### What It Does

- Plays internet radio streams over Wi-Fi.
- Shows station, playback, Wi-Fi, volume, and battery information on the LCD.
- Loads radio stations from `config.txt` on the SD card.
- Supports up to 8 saved stations.
- Saves the last volume setting inside the ESP32, so it is restored after power-on.
- Stores the Wi-Fi password inside the ESP32 after first setup, then clears it from the SD card.
- Supports battery use with the board's hardware PWR button.

### SD Card Setup

Create a file named `config.txt` in the root of the SD card.

The file format is:

```text
YourWiFiSSID
YourWiFiPassword
https://first-radio-stream-url
https://second-radio-stream-url
https://third-radio-stream-url
```

Line meaning:

1. Wi-Fi SSID.
2. Wi-Fi password.
3. First radio stream URL.
4. More radio stream URLs, one per line.

Notes:

- Maximum number of stations: 8.
- Extra station lines are ignored.
- Empty station lines are ignored.
- Wi-Fi passwords from 1 to 64 characters are supported.
- On first successful startup, the ESP32 saves the Wi-Fi password internally and clears only the second line of `config.txt`.
- After that, the file should look like this, with line 2 intentionally empty:

```text
YourWiFiSSID

https://first-radio-stream-url
https://second-radio-stream-url
```

You can search for web radio stream URLs at [fmstream.org](https://fmstream.org/).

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

### Main Features

- SD card configuration through `SD_MMC`.
- Wi-Fi connection through `WiFiMulti`.
- Audio streaming through `Audio`.
- LCD rendering through `Arduino_GFX` and `LovyanGFX` sprites.
- ES8311 codec initialization through the local driver.
- Button handling through `OneButton`.
- Persistent volume storage through ESP32 `Preferences`.
- Wi-Fi password import and secure local storage through ESP32 `Preferences`.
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

At startup, the firmware mounts the SD card and reads `/config.txt`.

- SSID is always read from line 1 of the SD card.
- If line 2 contains a password, the password is used, saved to ESP32 NVS, verified, and then line 2 is cleared.
- If line 2 is empty, the password is loaded from ESP32 NVS.
- If saving the password fails, the SD card password line is left untouched.
- Station URLs are read from line 3 onward, with a maximum of 8 stations.

The sketch prints serial diagnostics for SD mounting, config parsing, Wi-Fi status, station loading, volume persistence, and power handling. The Wi-Fi password itself is not printed.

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
