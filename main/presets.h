// Saved "shot" presets: a snapshot of the four simple motor duty cycles plus
// an optional vertical-angle target, stored in NVS so presets survive
// reboot (unlike the vertical position estimate itself, which does not).
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#define PRESET_SLOT_COUNT 8

typedef struct {
    uint8_t duty_upper_percent;
    uint8_t duty_lower_percent;
    uint8_t duty_feeder_percent;
    uint8_t duty_sweep_percent;
    bool has_vertical_angle;
    float vertical_angle_deg;
    uint8_t vertical_seek_duty_percent;
} shot_preset_t;

// Opens the NVS namespace used for presets. Must be called after
// nvs_flash_init().
esp_err_t presets_init(void);

// Fills preset with the motors' current commanded duty cycles, and includes
// the vertical angle only if the vertical motor is currently homed.
void presets_capture_current(shot_preset_t *preset);

esp_err_t presets_save(uint8_t slot, const shot_preset_t *preset);

// Returns ESP_ERR_NVS_NOT_FOUND if the slot has never been saved.
esp_err_t presets_load(uint8_t slot, shot_preset_t *out_preset);

// Loads slot and applies it: sets the four motor duty cycles immediately,
// and starts a vertical-angle seek if the preset has one and the vertical
// motor is homed (the angle target is silently skipped otherwise, since it
// cannot be trusted without homing).
esp_err_t presets_apply(uint8_t slot);
