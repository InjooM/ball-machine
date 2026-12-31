#include "esp_err.h"
#include "esp_log.h"
#include "nvs_flash.h"

#include "ble_service.h"
#include "motor_control.h"
#include "ota_service.h"
#include "presets.h"
#include "pwm_channel.h"
#include "vertical_motor.h"

static const char *TAG = "ball_machine";

static void init_nvs(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
}

void app_main(void)
{
    ESP_LOGI(TAG, "Ball machine controller starting");

    // All motors stay off until explicitly commanded; nothing here drives
    // any output non-zero at boot, and no prior vertical position or
    // emergency-stop state is restored across reboot.
    init_nvs();

    motor_control_init();
    vertical_motor_init();
    ESP_ERROR_CHECK(pwm_channel_start_ramp_task());
    ESP_ERROR_CHECK(presets_init());
    ESP_ERROR_CHECK(ble_service_init());

    // Must run after every other module above has had a chance to
    // initialize without crashing/hanging: this is what confirms a new OTA
    // update as valid and cancels the bootloader's pending rollback.
    ota_service_init();

    ESP_LOGI(TAG, "Ball machine controller ready");
}
