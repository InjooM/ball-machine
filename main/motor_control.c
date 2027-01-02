#include "motor_control.h"

#include "esp_log.h"
#include "pin_config.h"
#include "pwm_channel.h"

static const char *TAG = "motor_control";

static pwm_channel_handle_t s_handles[MOTOR_COUNT];
static bool s_initialized;
static uint8_t s_launcher_speed_percent;
static int8_t s_launcher_spin_percent;
static uint8_t s_launcher_gain_percent = 30;

static uint8_t clamp_percent(uint8_t percent)
{
    return percent > 100 ? 100 : percent;
}

static void set_motor_target(motor_id_t motor, uint8_t duty_percent)
{
    pwm_channel_set_target_percent(s_handles[motor],
                                   clamp_percent(duty_percent));
}

static void update_launcher_state_from_targets(void)
{
    int32_t upper = motor_control_get_duty_percent(MOTOR_UPPER);
    int32_t lower = motor_control_get_duty_percent(MOTOR_LOWER);
    int32_t speed = (upper + lower + 1) / 2;

    s_launcher_speed_percent = (uint8_t)speed;
    if (speed == 0 || s_launcher_gain_percent == 0) {
        s_launcher_spin_percent = 0;
        return;
    }

    int32_t spin =
        (lower - upper) * 10000 /
        (2 * speed * s_launcher_gain_percent);
    if (spin < -100) {
        spin = -100;
    } else if (spin > 100) {
        spin = 100;
    }
    s_launcher_spin_percent = (int8_t)spin;
}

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
    if ((motor == MOTOR_UPPER || motor == MOTOR_LOWER) &&
        duty_percent > DUTY_CYCLE_MAX_PERCENT_PROPULSION_MOTORS) {
        ESP_LOGW(TAG,
                 "Duty percent %u exceeds maximum allowed value of %u for "
                 "propulsion motors",
                 duty_percent,
                 DUTY_CYCLE_MAX_PERCENT_PROPULSION_MOTORS);
        duty_percent = DUTY_CYCLE_MAX_PERCENT_PROPULSION_MOTORS;
    } else {
        duty_percent = clamp_percent(duty_percent);
    }

    set_motor_target(motor, duty_percent);
    if (motor == MOTOR_UPPER || motor == MOTOR_LOWER) {
        update_launcher_state_from_targets();
    }
}

uint8_t motor_control_get_duty_percent(motor_id_t motor)
{
    if (motor >= MOTOR_COUNT) {
        return 0;
    }
    return pwm_channel_get_target_percent(s_handles[motor]);
}

void motor_control_set_launcher_mix(uint8_t speed_percent,
                                    int8_t spin_percent,
                                    uint8_t gain_percent)
{
    uint8_t speed = clamp_percent(speed_percent);
    int8_t spin = spin_percent;
    if (spin < -100) {
        spin = -100;
    } else if (spin > 100) {
        spin = 100;
    }
    uint8_t gain =
        gain_percent > LAUNCHER_MAX_SPIN_GAIN_PERCENT
            ? LAUNCHER_MAX_SPIN_GAIN_PERCENT
            : gain_percent;

    launcher_mixer_output_t output =
        launcher_mixer_calculate(speed, spin, gain);
    set_motor_target(MOTOR_UPPER, output.upper_duty_percent);
    set_motor_target(MOTOR_LOWER, output.lower_duty_percent);

    s_launcher_speed_percent = speed;
    s_launcher_spin_percent = spin;
    s_launcher_gain_percent = gain;
}

uint8_t motor_control_get_launcher_speed_percent(void)
{
    return s_launcher_speed_percent;
}

int8_t motor_control_get_launcher_spin_percent(void)
{
    return s_launcher_spin_percent;
}

uint8_t motor_control_get_launcher_gain_percent(void)
{
    return s_launcher_gain_percent;
}

void motor_control_stop_all(void)
{
    for (motor_id_t motor = 0; motor < MOTOR_COUNT; motor++) {
        motor_control_set_duty_percent(motor, 0);
    }
    s_launcher_speed_percent = 0;
    s_launcher_spin_percent = 0;
}

void motor_control_emergency_stop(void)
{
    s_launcher_speed_percent = 0;
    s_launcher_spin_percent = 0;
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
