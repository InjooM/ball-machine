#include "pwm_channel.h"

#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "pin_config.h"

#define PWM_CHANNEL_MAX 8

static const char *TAG = "pwm_channel";

typedef struct {
    bool in_use;
    const char *name;
    ledc_mode_t speed_mode;
    ledc_channel_t channel;
    ledc_timer_t timer;
    gpio_num_t gpio;
    uint32_t target_duty_count;  // written by control calls
    uint32_t current_duty_count; // owned by the ramp task
} pwm_channel_t;

static pwm_channel_t s_channels[PWM_CHANNEL_MAX];
static uint8_t s_channel_count;
static bool s_timer_configured[LEDC_TIMER_MAX];
static volatile bool s_emergency_stopped;
static TaskHandle_t s_ramp_task_handle;

static uint32_t percent_to_counts(uint8_t percent)
{
    if (percent > 100) {
        percent = 100;
    }
    return (PWM_DUTY_MAX_COUNT * percent + 50) / 100;
}

static uint8_t counts_to_percent(uint32_t counts)
{
    return (uint8_t)((counts * 100 + PWM_DUTY_MAX_COUNT / 2) / PWM_DUTY_MAX_COUNT);
}

static uint32_t ramp_step_counts(void)
{
    uint32_t steps = PWM_RAMP_FULL_SCALE_MS / PWM_RAMP_UPDATE_INTERVAL_MS;
    if (steps == 0) {
        steps = 1;
    }
    uint32_t step = PWM_DUTY_MAX_COUNT / steps;
    return step == 0 ? 1 : step;
}

pwm_channel_handle_t pwm_channel_register(const char *name,
                                           ledc_timer_t timer,
                                           ledc_channel_t channel,
                                           gpio_num_t gpio,
                                           uint32_t freq_hz)
{
    if (s_channel_count >= PWM_CHANNEL_MAX) {
        ESP_LOGE(TAG, "No free channel slots for %s", name);
        return PWM_CHANNEL_INVALID_HANDLE;
    }

    const ledc_mode_t speed_mode = LEDC_LOW_SPEED_MODE;

    if (!s_timer_configured[timer]) {
        ledc_timer_config_t timer_cfg = {
            .speed_mode = speed_mode,
            .timer_num = timer,
            .duty_resolution = PWM_DUTY_RESOLUTION_BITS,
            .freq_hz = freq_hz,
            .clk_cfg = LEDC_AUTO_CLK,
        };
        ESP_ERROR_CHECK(ledc_timer_config(&timer_cfg));
        s_timer_configured[timer] = true;
    }

    ledc_channel_config_t channel_cfg = {
        .speed_mode = speed_mode,
        .channel = channel,
        .timer_sel = timer,
        .intr_type = LEDC_INTR_DISABLE,
        .gpio_num = gpio,
        .duty = 0,
        .hpoint = 0,
    };
    ESP_ERROR_CHECK(ledc_channel_config(&channel_cfg));

    pwm_channel_handle_t handle = s_channel_count++;
    s_channels[handle] = (pwm_channel_t) {
        .in_use = true,
        .name = name,
        .speed_mode = speed_mode,
        .channel = channel,
        .timer = timer,
        .gpio = gpio,
        .target_duty_count = 0,
        .current_duty_count = 0,
    };
    return handle;
}

static void apply_duty(pwm_channel_t *ch, uint32_t counts)
{
    ch->current_duty_count = counts;
    ESP_ERROR_CHECK(ledc_set_duty(ch->speed_mode, ch->channel, counts));
    ESP_ERROR_CHECK(ledc_update_duty(ch->speed_mode, ch->channel));
}

static void ramp_task(void *arg)
{
    const uint32_t step = ramp_step_counts();

    while (1) {
        for (uint8_t i = 0; i < s_channel_count; i++) {
            pwm_channel_t *ch = &s_channels[i];
            if (!ch->in_use) {
                continue;
            }

            uint32_t target = s_emergency_stopped ? 0 : ch->target_duty_count;
            if (ch->current_duty_count == target) {
                continue;
            }

            uint32_t next;
            if (ch->current_duty_count < target) {
                next = ch->current_duty_count + step;
                if (next > target) {
                    next = target;
                }
            } else {
                uint32_t decrement = ch->current_duty_count - target;
                next = (decrement > step) ? ch->current_duty_count - step : target;
            }
            apply_duty(ch, next);
        }

        vTaskDelay(pdMS_TO_TICKS(PWM_RAMP_UPDATE_INTERVAL_MS));
    }
}

esp_err_t pwm_channel_start_ramp_task(void)
{
    if (s_ramp_task_handle != NULL) {
        return ESP_OK;
    }

    BaseType_t ok = xTaskCreate(ramp_task, "pwm_ramp", 3072, NULL, 5,
                                &s_ramp_task_handle);
    return ok == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

void pwm_channel_set_target_percent(pwm_channel_handle_t handle, uint8_t percent)
{
    if (handle >= s_channel_count || !s_channels[handle].in_use) {
        ESP_LOGE(TAG, "Invalid PWM channel handle %u", handle);
        return;
    }
    s_channels[handle].target_duty_count = percent_to_counts(percent);
}

uint8_t pwm_channel_get_target_percent(pwm_channel_handle_t handle)
{
    if (handle >= s_channel_count || !s_channels[handle].in_use) {
        return 0;
    }
    return counts_to_percent(s_channels[handle].target_duty_count);
}

uint8_t pwm_channel_get_current_percent(pwm_channel_handle_t handle)
{
    if (handle >= s_channel_count || !s_channels[handle].in_use) {
        return 0;
    }
    return counts_to_percent(s_channels[handle].current_duty_count);
}

void pwm_channel_emergency_stop_all(void)
{
    s_emergency_stopped = true;
    for (uint8_t i = 0; i < s_channel_count; i++) {
        pwm_channel_t *ch = &s_channels[i];
        if (ch->in_use) {
            ch->target_duty_count = 0;
            apply_duty(ch, 0);
        }
    }
    ESP_LOGW(TAG, "Emergency stop latched; all PWM outputs at 0%%");
}

bool pwm_channel_is_emergency_stopped(void)
{
    return s_emergency_stopped;
}

void pwm_channel_clear_emergency_stop(void)
{
    s_emergency_stopped = false;
    ESP_LOGI(TAG, "Emergency stop cleared");
}
