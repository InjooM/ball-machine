#include "presets.h"

#include <stdio.h>

#include "esp_log.h"
#include "motor_control.h"
#include "nvs.h"
#include "pin_config.h"
#include "vertical_motor.h"

static const char *TAG = "presets";
#define NVS_NAMESPACE "ball_presets"

static nvs_handle_t s_nvs_handle;

static void slot_key(uint8_t slot, char *buf, size_t buf_len)
{
    snprintf(buf, buf_len, "slot%u", (unsigned)slot);
}

esp_err_t presets_init(void)
{
    return nvs_open(NVS_NAMESPACE, NVS_READWRITE, &s_nvs_handle);
}

void presets_capture_current(shot_preset_t *preset)
{
    *preset = (shot_preset_t) {
        .duty_upper_percent = motor_control_get_duty_percent(MOTOR_UPPER),
        .duty_lower_percent = motor_control_get_duty_percent(MOTOR_LOWER),
        .duty_feeder_percent = motor_control_get_duty_percent(MOTOR_FEEDER),
        .duty_sweep_percent = motor_control_get_duty_percent(MOTOR_SWEEP),
        .has_vertical_angle = vertical_motor_is_homed(),
        .vertical_angle_deg = vertical_motor_get_angle_deg(),
        .vertical_seek_duty_percent = VERTICAL_DEFAULT_SEEK_DUTY_PERCENT,
    };
}

esp_err_t presets_save(uint8_t slot, const shot_preset_t *preset)
{
    if (slot >= PRESET_SLOT_COUNT) {
        return ESP_ERR_INVALID_ARG;
    }

    char key[16];
    slot_key(slot, key, sizeof(key));

    esp_err_t err = nvs_set_blob(s_nvs_handle, key, preset, sizeof(*preset));
    if (err != ESP_OK) {
        return err;
    }
    return nvs_commit(s_nvs_handle);
}

esp_err_t presets_load(uint8_t slot, shot_preset_t *out_preset)
{
    if (slot >= PRESET_SLOT_COUNT) {
        return ESP_ERR_INVALID_ARG;
    }

    char key[16];
    slot_key(slot, key, sizeof(key));

    size_t len = sizeof(*out_preset);
    return nvs_get_blob(s_nvs_handle, key, out_preset, &len);
}

esp_err_t presets_apply(uint8_t slot)
{
    shot_preset_t preset;
    esp_err_t err = presets_load(slot, &preset);
    if (err != ESP_OK) {
        return err;
    }

    motor_control_set_duty_percent(MOTOR_UPPER, preset.duty_upper_percent);
    motor_control_set_duty_percent(MOTOR_LOWER, preset.duty_lower_percent);
    motor_control_set_duty_percent(MOTOR_FEEDER, preset.duty_feeder_percent);
    motor_control_set_duty_percent(MOTOR_SWEEP, preset.duty_sweep_percent);

    if (preset.has_vertical_angle) {
        if (vertical_motor_is_homed()) {
            vertical_motor_seek_angle(preset.vertical_angle_deg,
                                       preset.vertical_seek_duty_percent);
        } else {
            ESP_LOGW(TAG, "Preset %u has a vertical angle but the motor is "
                          "not homed; skipping angle seek", slot);
        }
    }

    return ESP_OK;
}
