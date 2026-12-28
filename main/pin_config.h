// Central hardware configuration for the ball machine controller.
// Change pin assignments, PWM frequencies, and vertical-axis tuning here
// rather than scattering board-specific values through the rest of the code.
#pragma once

#include "driver/gpio.h"
#include "driver/ledc.h"

// --- Motor driver outputs -------------------------------------------------
// Upper and Lower are driven by BTS7960 modules in one direction only.
#define PIN_MOTOR_UPPER         GPIO_NUM_32
#define PIN_MOTOR_LOWER         GPIO_NUM_19

// Vertical angle motor (BTS7960): exactly one of these two is ever active.
#define PIN_MOTOR_VERTICAL_UP   GPIO_NUM_26 // increases the estimated angle
#define PIN_MOTOR_VERTICAL_DOWN GPIO_NUM_27 // decreases the estimated angle

// Feeder and Sweep are driven by XY-MOS modules.
#define PIN_MOTOR_FEEDER        GPIO_NUM_17
#define PIN_MOTOR_SWEEP         GPIO_NUM_16

// --- PWM frequency groups --------------------------------------------------
// The ESP32 LEDC peripheral provides 4 low-speed timers; outputs that share
// a timer must share a frequency, but keep independent duty cycles.
#define PWM_FREQ_LAUNCHER_HZ    200 // shared: Upper + Lower
#define PWM_FREQ_FEED_SWEEP_HZ  200 // shared: Feeder + Sweep
#define PWM_FREQ_VERTICAL_HZ    200 // shared: Vertical Up + Vertical Down

#define PWM_DUTY_RESOLUTION_BITS LEDC_TIMER_10_BIT
#define PWM_DUTY_MAX_COUNT       ((1u << PWM_DUTY_RESOLUTION_BITS) - 1u)

// --- Duty ramping ------------------------------------------------------
// All duty-cycle changes are ramped for safety instead of stepping instantly.
#define PWM_RAMP_FULL_SCALE_MS      3000 // time to ramp from 0% to 100%
#define PWM_RAMP_UPDATE_INTERVAL_MS 20

// --- Vertical angle estimation ---------------------------------------
// There is no limit switch or position sensor: the current angle is only an
// estimate, integrated from commanded duty cycle and elapsed time using the
// placeholder calibration below. It WILL drift and requires periodic manual
// re-homing. Replace PWM_VERTICAL_DEG_PER_SEC_AT_FULL_DUTY once the real
// screw/motor combination has been measured.
#define VERTICAL_ANGLE_MIN_DEG                 20.0f
#define VERTICAL_ANGLE_MAX_DEG                 45.0f
#define VERTICAL_HOME_ANGLE_DEG                45.0f
#define VERTICAL_DEG_PER_SEC_AT_FULL_DUTY       5.0f // TODO: calibrate
#define VERTICAL_SEEK_TOLERANCE_DEG             0.5f
#define VERTICAL_DEFAULT_SEEK_DUTY_PERCENT      40
