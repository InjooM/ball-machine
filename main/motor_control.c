#include "motor_control.h"

#include "esp_log.h"
#include "pin_config.h"
#include "pwm_channel.h"

static const char *TAG = "motor_control";

static pwm_channel_handle_t s_handles[MOTOR_COUNT];
static bool s_initialized;

void motor_control_init(void)
{
    if (s_initialized) {
        return;
    }

    s_handles[MOTOR_UPPER] = pwm_channel_register(
        "upper", LEDC_TIMER_0, LEDC_CHANNEL_0, PIN_MOTOR_UPPER,
        PWM_FREQ_LAUNCHER_HZ);
    s_handles[MOTOR_LOWER] = pwm_channel_register(
        "lower", LEDC_TIMER_0, LEDC_CHANNEL_1, PIN_MOTOR_LOWER,
        PWM_FREQ_LAUNCHER_HZ);
    s_handles[MOTOR_FEEDER] = pwm_channel_register(
        "feeder", LEDC_TIMER_1, LEDC_CHANNEL_2, PIN_MOTOR_FEEDER,
        PWM_FREQ_FEED_SWEEP_HZ);
    s_handles[MOTOR_SWEEP] = pwm_channel_register(
        "sweep", LEDC_TIMER_1, LEDC_CHANNEL_3, PIN_MOTOR_SWEEP,
        PWM_FREQ_FEED_SWEEP_HZ);

    s_initialized = true;
    ESP_LOGI(TAG, "Upper, Lower, Feeder, and Sweep motors configured");
}

void motor_control_set_duty_percent(motor_id_t motor, uint8_t duty_percent)
{
    if (motor >= MOTOR_COUNT) {
        ESP_LOGE(TAG, "Invalid motor id %d", motor);
        return;
    }
    // Limit duty percent for propulsion motors (Upper and Lower) to the defined maximum.
    if (motor == MOTOR_UPPER || motor == MOTOR_LOWER) {
        if (duty_percent > DUTY_CYCLE_MAX_PERCENT_PROPULSION_MOTORS) {
            ESP_LOGW(TAG, "Duty percent %u exceeds maximum allowed value of %u for propulsion motors", duty_percent, DUTY_CYCLE_MAX_PERCENT_PROPULSION_MOTORS);
            duty_percent = DUTY_CYCLE_MAX_PERCENT_PROPULSION_MOTORS;
        }
    }
    pwm_channel_set_target_percent(s_handles[motor], duty_percent);
}

uint8_t motor_control_get_duty_percent(motor_id_t motor)
{
    if (motor >= MOTOR_COUNT) {
        return 0;
    }
    return pwm_channel_get_target_percent(s_handles[motor]);
}

void motor_control_stop_all(void)
{
    for (motor_id_t motor = 0; motor < MOTOR_COUNT; motor++) {
        motor_control_set_duty_percent(motor, 0);
    }
}

void motor_control_emergency_stop(void)
{
    pwm_channel_emergency_stop_all();
}

bool motor_control_is_emergency_stopped(void)
{
    return pwm_channel_is_emergency_stopped();
}

void motor_control_clear_emergency_stop(void)
{
    pwm_channel_clear_emergency_stop();
}
