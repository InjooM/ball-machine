// Over-the-air (OTA) firmware update support.
//
// The ESP32 cannot run its normal BLE motor-control service and a Wi-Fi
// update server at the same time in this implementation (to keep the radio
// usage and failure modes simple for a first version), so entering update
// mode is a one-way trip until the device reboots:
//
//   1. A phone sends CMD_ENTER_OTA_MODE over BLE (see ble_service.c).
//   2. ota_service_enter_update_mode() immediately latches the emergency
//      stop (all motors off and locked), stops the BLE service, and starts
//      a Wi-Fi access point + a minimal HTTP server.
//   3. The user manually switches their phone's Wi-Fi to that access point
//      and browses to http://192.168.4.1/, which serves a bare-bones file
//      upload page.
//   4. Uploading a valid ball_machine.bin writes it to the inactive OTA
//      partition and reboots into it. The new firmware is only treated as
//      permanently valid after ota_service_init() confirms a healthy boot
//      (see ota_service_mark_valid()); otherwise the bootloader
//      automatically rolls back to the previous firmware.
//   5. Uploading nothing and instead loading http://192.168.4.1/cancel
//      reboots back into the current firmware without flashing anything.
//
// There is no authentication beyond the Wi-Fi access point password, and no
// HTTPS: treat this as suitable for private/offline use only, same as the
// BLE command service.
#pragma once

#include "esp_err.h"

// Must be called once at boot, after nvs_flash_init(). If this boot followed
// a successful OTA update, this confirms the new firmware as valid so the
// bootloader will not roll back to the previous slot on the next reset.
void ota_service_init(void);

// Stops all motors (latched, non-ramped), tears down the BLE service, and
// starts the Wi-Fi AP + HTTP update server. Does not return to normal
// operation; the device stays in update mode until it reboots (either from
// a completed/cancelled update, or a manual power cycle).
esp_err_t ota_service_enter_update_mode(void);
