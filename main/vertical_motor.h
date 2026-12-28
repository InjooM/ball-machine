// Vertical Angle motor control.
//
// GPIO26 and GPIO27 drive opposite directions of the same BTS7960 module and
// are mutually exclusive: before switching direction, the active output is
// ramped down to 0% and held there until confirmed off.
//
// There is no limit switch or position sensor. The current angle is only an
// ESTIMATE, integrated from commanded duty cycle and elapsed time using a
// placeholder calibration constant (see pin_config.h). It will drift over
// time and after any uncommanded movement (e.g. power loss); the estimate is
// never persisted across reboot and the mechanism must be re-homed manually
// via vertical_motor_set_home() before angle-based commands are trusted.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

typedef enum {
    VERTICAL_DIR_STOP = 0,
    VERTICAL_DIR_UP,   // increases the estimated angle (GPIO26)
    VERTICAL_DIR_DOWN, // decreases the estimated angle (GPIO27)
} vertical_direction_t;

// Configures GPIO26/GPIO27 and starts the vertical control task.
// motor_control_init() must be called first (or independently; both share
// the same underlying pwm_channel ramp task).
void vertical_motor_init(void);

// Manually jogs the vertical motor in a direction at a given duty cycle.
// Does not require homing. Passing VERTICAL_DIR_STOP stops any motion
// (including an in-progress seek) and ramps the active output to 0%.
void vertical_motor_jog(vertical_direction_t direction, uint8_t duty_percent);

// Marks the current physical position as angle_deg (clamped to
// [VERTICAL_ANGLE_MIN_DEG, VERTICAL_ANGLE_MAX_DEG]) and enables angle-based
// commands. Intended to be called after the user manually positions the
// mechanism at a known angle.
void vertical_motor_set_home(float angle_deg);

bool vertical_motor_is_homed(void);

// Best-effort estimated angle in degrees. Meaningless until homed.
float vertical_motor_get_angle_deg(void);

// Drives toward angle_deg at duty_percent and stops automatically once
// within tolerance. Returns ESP_ERR_INVALID_STATE if not yet homed, or
// ESP_ERR_INVALID_ARG if angle_deg is outside the allowed software range.
esp_err_t vertical_motor_seek_angle(float angle_deg, uint8_t duty_percent);

vertical_direction_t vertical_motor_get_direction(void);
uint8_t vertical_motor_get_duty_percent(void);
