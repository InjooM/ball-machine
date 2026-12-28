// Generic ramped PWM channel registry built on top of the ESP32 LEDC
// peripheral. Higher-level modules (motor_control, vertical_motor) register
// channels here; this module owns the single ramp task and the global
// emergency stop so that every registered output is covered by both.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_err.h"

typedef uint8_t pwm_channel_handle_t;

#define PWM_CHANNEL_INVALID_HANDLE UINT8_MAX

// Configures and registers a new ramped PWM output. The LEDC timer is
// (re)configured for freq_hz on first use of that (speed_mode, timer) pair;
// subsequent channels sharing a timer must request the same frequency.
pwm_channel_handle_t pwm_channel_register(const char *name,
                                           ledc_timer_t timer,
                                           ledc_channel_t channel,
                                           gpio_num_t gpio,
                                           uint32_t freq_hz);

// Starts the single background task that ramps every registered channel's
// output toward its target duty cycle. Call once after all channels needed
// at startup have been registered.
esp_err_t pwm_channel_start_ramp_task(void);

// Sets the ramp target for a channel, expressed as 0-100% duty cycle. The
// actual hardware duty cycle moves toward this value at a fixed rate; it
// does not change instantaneously.
void pwm_channel_set_target_percent(pwm_channel_handle_t handle,
                                     uint8_t percent);

uint8_t pwm_channel_get_target_percent(pwm_channel_handle_t handle);

// Returns the current, ramped duty cycle (0-100%), i.e. what is actually
// being driven onto the GPIO right now.
uint8_t pwm_channel_get_current_percent(pwm_channel_handle_t handle);

// Immediately (not ramped) drives every registered channel to 0% duty and
// latches a global emergency-stop flag. While latched, new targets set via
// pwm_channel_set_target_percent() are accepted but not applied to hardware.
void pwm_channel_emergency_stop_all(void);

bool pwm_channel_is_emergency_stopped(void);

// Clears the emergency-stop latch. Channels remain at 0% until new targets
// are explicitly set; nothing resumes motion on its own.
void pwm_channel_clear_emergency_stop(void);
