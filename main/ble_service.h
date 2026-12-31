// BLE (NimBLE) command and status service, so an Android phone can control
// the ball machine without joining Wi-Fi.
//
// Exposes one custom GATT service with:
//  - a write-only Command characteristic (see ble_command_opcode_t below)
//  - a read/notify Status characteristic (see ble_status_t below)
//
// There is no pairing/bonding or encryption in this first version: anyone
// within BLE range who connects can issue commands. Treat this as suitable
// for private/offline use only; add NimBLE security (passkey pairing) before
// relying on this for anything untrusted.
#pragma once

#include "esp_err.h"

// Initializes NimBLE, registers the GATT service, and starts advertising.
// Must be called after nvs_flash_init(), motor_control_init(),
// vertical_motor_init(), and presets_init().
esp_err_t ble_service_init(void);

// Disconnects any connected phone, stops advertising, and tears down the
// NimBLE host. Intended for entering OTA update mode (see ota_service.h),
// which does not attempt to resume BLE afterwards; the device reboots
// instead. Not intended to be called more than once per boot.
void ble_service_stop(void);
