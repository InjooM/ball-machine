#include "vertical_motor.h"

#include <math.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "pin_config.h"
#include "pwm_channel.h"

static const char *TAG = "vertical_motor";

static pwm_channel_handle_t s_up_handle;
static pwm_channel_handle_t s_down_handle;

// Requested by vertical_motor_jog()/vertical_motor_seek_angle(); applied by
// the control task, which enforces the "ramp down before switching
// direction" interlock.
static volatile vertical_direction_t s_requested_direction = VERTICAL_DIR_STOP;
static volatile uint8_t s_requested_duty_percent;

// Direction currently energized (may lag the request while ramping down).
static vertical_direction_t s_active_direction = VERTICAL_DIR_STOP;

static volatile bool s_homed;
static volatile float s_angle_deg = VERTICAL_HOME_ANGLE_DEG;

static volatile bool s_seeking;
static float s_seek_target_deg;

static pwm_channel_handle_t active_channel_handle(vertical_direction_t dir)
{
    switch (dir) {
    case VERTICAL_DIR_UP:
        return s_up_handle;
    case VERTICAL_DIR_DOWN:
        return s_down_handle;
    default:
        return PWM_CHANNEL_INVALID_HANDLE;
    }
}

static void clamp_angle_and_stop_at_bounds(void)
{
    if (s_angle_deg >= VERTICAL_ANGLE_MAX_DEG) {
        s_angle_deg = VERTICAL_ANGLE_MAX_DEG;
        if (s_active_direction == VERTICAL_DIR_UP) {
            s_requested_direction = VERTICAL_DIR_STOP;
            s_seeking = false;
        }
    } else if (s_angle_deg <= VERTICAL_ANGLE_MIN_DEG) {
        s_angle_deg = VERTICAL_ANGLE_MIN_DEG;
        if (s_active_direction == VERTICAL_DIR_DOWN) {
            s_requested_direction = VERTICAL_DIR_STOP;
            s_seeking = false;
        }
    }
}

static void vertical_task(void *arg)
{
    int64_t last_update_us = esp_timer_get_time();

    while (1) {
        if (pwm_channel_is_emergency_stopped()) {
            // Don't let a stale request resume motion once the estop clears.
            s_requested_direction = VERTICAL_DIR_STOP;
            s_seeking = false;
        }

        vertical_direction_t requested_direction = s_requested_direction;
        uint8_t requested_duty_percent = s_requested_duty_percent;

        if (requested_direction != s_active_direction) {
            // Direction change (including a stop request): ramp the active
            // output down to 0% first, and only energize the new direction
            // once it is confirmed off, so GPIO26/GPIO27 are never both
            // driven at once.
            pwm_channel_handle_t current_handle =
                active_channel_handle(s_active_direction);
            if (current_handle != PWM_CHANNEL_INVALID_HANDLE) {
                pwm_channel_set_target_percent(current_handle, 0);
            }

            bool current_off = (current_handle == PWM_CHANNEL_INVALID_HANDLE) ||
                (pwm_channel_get_current_percent(current_handle) == 0);
            if (current_off) {
                s_active_direction = requested_direction;
                pwm_channel_handle_t new_handle =
                    active_channel_handle(s_active_direction);
                if (new_handle != PWM_CHANNEL_INVALID_HANDLE) {
                    pwm_channel_set_target_percent(new_handle, requested_duty_percent);
                }
            }
        } else if (s_active_direction != VERTICAL_DIR_STOP) {
            // Same direction: allow live duty-cycle updates.
            pwm_channel_set_target_percent(active_channel_handle(s_active_direction),
                                            requested_duty_percent);
        }

        int64_t now_us = esp_timer_get_time();
        float dt_sec = (now_us - last_update_us) / 1.0e6f;
        last_update_us = now_us;

        if (s_active_direction != VERTICAL_DIR_STOP) {
            uint8_t current_percent =
                pwm_channel_get_current_percent(active_channel_handle(s_active_direction));
            float rate_deg_per_sec =
                VERTICAL_DEG_PER_SEC_AT_FULL_DUTY * (current_percent / 100.0f);
            float sign = (s_active_direction == VERTICAL_DIR_UP) ? 1.0f : -1.0f;
            s_angle_deg += sign * rate_deg_per_sec * dt_sec;
            clamp_angle_and_stop_at_bounds();
        }

        if (s_seeking) {
            float remaining = s_seek_target_deg - s_angle_deg;
            if (fabsf(remaining) <= VERTICAL_SEEK_TOLERANCE_DEG) {
                s_seeking = false;
                s_requested_direction = VERTICAL_DIR_STOP;
            }
        }

        vTaskDelay(pdMS_TO_TICKS(PWM_RAMP_UPDATE_INTERVAL_MS));
    }
}

void vertical_motor_init(void)
{
    s_up_handle = pwm_channel_register("vertical_up", LEDC_TIMER_2, LEDC_CHANNEL_4,
                                        PIN_MOTOR_VERTICAL_UP, PWM_FREQ_VERTICAL_HZ);
    s_down_handle = pwm_channel_register("vertical_down", LEDC_TIMER_2, LEDC_CHANNEL_5,
                                          PIN_MOTOR_VERTICAL_DOWN, PWM_FREQ_VERTICAL_HZ);

    xTaskCreate(vertical_task, "vertical_motor", 3072, NULL, 5, NULL);
    ESP_LOGI(TAG, "Vertical angle motor configured (not yet homed)");
}

void vertical_motor_jog(vertical_direction_t direction, uint8_t duty_percent)
{
    s_seeking = false;
    s_requested_duty_percent = duty_percent;
    s_requested_direction = direction;
}

void vertical_motor_set_home(float angle_deg)
{
    if (angle_deg < VERTICAL_ANGLE_MIN_DEG) {
        angle_deg = VERTICAL_ANGLE_MIN_DEG;
    } else if (angle_deg > VERTICAL_ANGLE_MAX_DEG) {
        angle_deg = VERTICAL_ANGLE_MAX_DEG;
    }
    s_angle_deg = angle_deg;
    s_homed = true;
    ESP_LOGI(TAG, "Homed at %.1f degrees", (double)angle_deg);
}

bool vertical_motor_is_homed(void)
{
    return s_homed;
}

float vertical_motor_get_angle_deg(void)
{
    return s_angle_deg;
}

esp_err_t vertical_motor_seek_angle(float angle_deg, uint8_t duty_percent)
{
    if (!s_homed) {
        return ESP_ERR_INVALID_STATE;
    }
    if (angle_deg < VERTICAL_ANGLE_MIN_DEG || angle_deg > VERTICAL_ANGLE_MAX_DEG) {
        return ESP_ERR_INVALID_ARG;
    }

    float remaining = angle_deg - s_angle_deg;
    if (fabsf(remaining) <= VERTICAL_SEEK_TOLERANCE_DEG) {
        vertical_motor_jog(VERTICAL_DIR_STOP, 0);
        return ESP_OK;
    }

    s_seek_target_deg = angle_deg;
    s_seeking = true;
    s_requested_duty_percent = duty_percent;
    s_requested_direction = (remaining > 0) ? VERTICAL_DIR_UP : VERTICAL_DIR_DOWN;
    return ESP_OK;
}

vertical_direction_t vertical_motor_get_direction(void)
{
    return s_active_direction;
}

uint8_t vertical_motor_get_duty_percent(void)
{
    pwm_channel_handle_t handle = active_channel_handle(s_active_direction);
    if (handle == PWM_CHANNEL_INVALID_HANDLE) {
        return 0;
    }
    return pwm_channel_get_target_percent(handle);
}
