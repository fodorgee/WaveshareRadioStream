#include "UsbStorage.h"

#include <Arduino.h>
#include <USB.h>
#include <USBMSC.h>
#include <esp_partition.h>
#include <wear_levelling.h>
#include <stdlib.h>
#include <string.h>

extern USBCDC USBSerial;

namespace {
USBMSC MSC;
wl_handle_t wlHandle = WL_INVALID_HANDLE;
uint8_t *sectorBuffer = nullptr;
size_t diskBytes = 0;
uint16_t diskBlockSize = 0;
bool usbReady = false;
bool mscReady = false;

int32_t mscRead(uint32_t lba, uint32_t offset, void *buffer, uint32_t bufsize) {
  if (wlHandle == WL_INVALID_HANDLE || !buffer || !diskBlockSize) return -1;
  if (offset > diskBlockSize) return -1;

  const uint64_t start = (uint64_t)lba * diskBlockSize + offset;
  if (start > diskBytes || bufsize > diskBytes - start) return -1;

  esp_err_t result = wl_read(wlHandle, (size_t)start, buffer, bufsize);
  return result == ESP_OK ? (int32_t)bufsize : -1;
}

int32_t mscWrite(uint32_t lba, uint32_t offset, uint8_t *buffer, uint32_t bufsize) {
  if (wlHandle == WL_INVALID_HANDLE || !buffer || !diskBlockSize || !sectorBuffer) return -1;
  if (offset > diskBlockSize) return -1;

  uint64_t position = (uint64_t)lba * diskBlockSize + offset;
  if (position > diskBytes || bufsize > diskBytes - position) return -1;

  uint32_t consumed = 0;
  while (consumed < bufsize) {
    const size_t sectorStart = (size_t)(position / diskBlockSize) * diskBlockSize;
    const size_t inSector = (size_t)(position % diskBlockSize);
    size_t chunk = diskBlockSize - inSector;
    if (chunk > bufsize - consumed) chunk = bufsize - consumed;

    // Preserve untouched bytes when TinyUSB delivers a partial logical block.
    if (inSector == 0 && chunk == diskBlockSize) {
      memcpy(sectorBuffer, buffer + consumed, diskBlockSize);
    } else {
      if (wl_read(wlHandle, sectorStart, sectorBuffer, diskBlockSize) != ESP_OK) return -1;
      memcpy(sectorBuffer + inSector, buffer + consumed, chunk);
    }

    // WL writes require an erase first. The MSC block size is the WL sector size,
    // and the read/modify/erase/write path keeps partial-block writes safe.
    if (wl_erase_range(wlHandle, sectorStart, diskBlockSize) != ESP_OK) return -1;
    if (wl_write(wlHandle, sectorStart, sectorBuffer, diskBlockSize) != ESP_OK) return -1;

    position += chunk;
    consumed += chunk;
  }

  return (int32_t)bufsize;
}

bool mscStartStop(uint8_t powerCondition, bool start, bool loadEject) {
  (void)powerCondition;
  (void)start;
  (void)loadEject;
  // Do not unmount on host eject; the firmware never accesses this volume again
  // until reset, and TinyUSB retains ownership until power-down.
  return true;
}
}

bool UsbStorage::begin() {
  if (usbReady) return mscReady;

  USBSerial.begin(115200);

  const esp_partition_t *partition = esp_partition_find_first(
    ESP_PARTITION_TYPE_DATA,
    ESP_PARTITION_SUBTYPE_DATA_FAT,
    "ffat"
  );

  if (partition && wl_mount(partition, &wlHandle) == ESP_OK) {
    diskBytes = wl_size(wlHandle);
    const size_t sectorSize = wl_sector_size(wlHandle);

    if (sectorSize > 0 && sectorSize <= UINT16_MAX && diskBytes >= sectorSize) {
      diskBlockSize = (uint16_t)sectorSize;
      sectorBuffer = (uint8_t *)malloc(diskBlockSize);

      if (sectorBuffer) {
        MSC.vendorID("WAVESHED");
        MSC.productID("WINRADIO_FLASH");
        MSC.productRevision("1.0");
        MSC.onStartStop(mscStartStop);
        MSC.onRead(mscRead);
        MSC.onWrite(mscWrite);
        MSC.isWritable(true);
        mscReady = MSC.begin((uint32_t)(diskBytes / diskBlockSize), diskBlockSize);
        MSC.mediaPresent(mscReady);
      }
    }
  }

  // Start the composite USB device even if flash MSC setup failed, so CDC remains
  // available for diagnostics. USB Mode must be USB-OTG (TinyUSB).
  USB.begin();
  usbReady = true;
  return mscReady;
}

bool UsbStorage::ready() {
  return usbReady && mscReady;
}
