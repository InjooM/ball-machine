#include "ble_service.h"

#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "host/ble_hs.h"
#include "host/ble_uuid.h"
#include "host/util/util.h"
#include "motor_control.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "ota_service.h"
#include "presets.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include "vertical_motor.h"

static const char *TAG = "ble_service";
#define DEVICE_NAME "BallMachine"
#define STATUS_NOTIFY_INTERVAL_MS 500

// Custom 128-bit UUIDs (not derived from any public BLE spec).
static const ble_uuid128_t s_service_uuid = BLE_UUID128_INIT(
    0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80,
    0x00, 0x40, 0x00, 0x10, 0x41, 0xac, 0x11, 0xba);
static const ble_uuid128_t s_command_chr_uuid = BLE_UUID128_INIT(
    0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80,
    0x00, 0x40, 0x00, 0x10, 0x41, 0xac, 0x11, 0xba);
static const ble_uuid128_t s_status_chr_uuid = BLE_UUID128_INIT(
    0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80,
    0x00, 0x40, 0x00, 0x10, 0x41, 0xac, 0x11, 0xba);

typedef enum {
    CMD_SET_DUTY = 0x01,             // [motor_id:1][duty_percent:1]
    CMD_VERTICAL_JOG = 0x02,         // [direction:1][duty_percent:1]
    CMD_VERTICAL_SEEK_ANGLE = 0x03,  // [angle_deg:float32][duty_percent:1]
    CMD_VERTICAL_HOME = 0x04,        // [angle_deg:float32]
    CMD_EMERGENCY_STOP = 0x05,       // (no payload)
    CMD_CLEAR_EMERGENCY_STOP = 0x06, // (no payload)
    CMD_PRESET_SAVE = 0x07,          // [slot:1]
    CMD_PRESET_APPLY = 0x08,         // [slot:1]
    CMD_ENTER_OTA_MODE = 0x09,       // (no payload) see ota_service.h
} ble_command_opcode_t;

typedef struct __attribute__((packed)) {
    uint8_t emergency_stopped;
    uint8_t vertical_homed;
    float vertical_angle_deg;
    uint8_t vertical_direction; // matches vertical_direction_t
    uint8_t vertical_duty_percent;
    uint8_t duty_upper_percent;
    uint8_t duty_lower_percent;
    uint8_t duty_feeder_percent;
    uint8_t duty_sweep_percent;
} ble_status_t;

static uint16_t s_status_val_handle;
static uint16_t s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
static bool s_status_subscribed;
static uint8_t s_own_addr_type;
static TaskHandle_t s_status_notify_task_handle;
static bool s_shutting_down;

static void enter_ota_mode_task(void *arg);
static int command_access_cb(uint16_t conn_handle, uint16_t attr_handle,
                              struct ble_gatt_access_ctxt *ctxt, void *arg);
static int status_access_cb(uint16_t conn_handle, uint16_t attr_handle,
                             struct ble_gatt_access_ctxt *ctxt, void *arg);
static int gap_event_handler(struct ble_gap_event *event, void *arg);

static const struct ble_gatt_svc_def s_gatt_services[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &s_service_uuid.u,
        .characteristics = (struct ble_gatt_chr_def[]) {
            {
                .uuid = &s_command_chr_uuid.u,
                .access_cb = command_access_cb,
                .flags = BLE_GATT_CHR_F_WRITE,
            },
            {
                .uuid = &s_status_chr_uuid.u,
                .access_cb = status_access_cb,
                .val_handle = &s_status_val_handle,
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY,
            },
            {
                0, // no more characteristics
            },
        },
    },
    {
        0, // no more services
    },
};

static void build_status(ble_status_t *status)
{
    *status = (ble_status_t) {
        .emergency_stopped = motor_control_is_emergency_stopped(),
        .vertical_homed = vertical_motor_is_homed(),
        .vertical_angle_deg = vertical_motor_get_angle_deg(),
        .vertical_direction = vertical_motor_get_direction(),
        .vertical_duty_percent = vertical_motor_get_duty_percent(),
        .duty_upper_percent = motor_control_get_duty_percent(MOTOR_UPPER),
        .duty_lower_percent = motor_control_get_duty_percent(MOTOR_LOWER),
        .duty_feeder_percent = motor_control_get_duty_percent(MOTOR_FEEDER),
        .duty_sweep_percent = motor_control_get_duty_percent(MOTOR_SWEEP),
    };
}

static int status_access_cb(uint16_t conn_handle, uint16_t attr_handle,
                             struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    if (ctxt->op != BLE_GATT_ACCESS_OP_READ_CHR) {
        return BLE_ATT_ERR_UNLIKELY;
    }

    ble_status_t status;
    build_status(&status);
    int rc = os_mbuf_append(ctxt->om, &status, sizeof(status));
    return rc == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

static int command_access_cb(uint16_t conn_handle, uint16_t attr_handle,
                              struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR) {
        return BLE_ATT_ERR_UNLIKELY;
    }

    uint8_t buf[8];
    uint16_t len = OS_MBUF_PKTLEN(ctxt->om);
    if (len == 0 || len > sizeof(buf)) {
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }
    if (ble_hs_mbuf_to_flat(ctxt->om, buf, sizeof(buf), &len) != 0) {
        return BLE_ATT_ERR_UNLIKELY;
    }

    uint8_t opcode = buf[0];
    switch (opcode) {
    case CMD_SET_DUTY:
        if (len < 3 || buf[1] >= MOTOR_COUNT) {
            return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
        }
        motor_control_set_duty_percent((motor_id_t)buf[1], buf[2]);
        break;

    case CMD_VERTICAL_JOG:
        if (len < 3 || buf[1] > VERTICAL_DIR_DOWN) {
            return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
        }
        vertical_motor_jog((vertical_direction_t)buf[1], buf[2]);
        break;

    case CMD_VERTICAL_SEEK_ANGLE: {
        if (len < 6) {
            return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
        }
        float angle_deg;
        memcpy(&angle_deg, &buf[1], sizeof(angle_deg));
        esp_err_t err = vertical_motor_seek_angle(angle_deg, buf[5]);
        if (err != ESP_OK) {
            return BLE_ATT_ERR_UNLIKELY;
        }
        break;
    }

    case CMD_VERTICAL_HOME: {
        if (len < 5) {
            return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
        }
        float angle_deg;
        memcpy(&angle_deg, &buf[1], sizeof(angle_deg));
        vertical_motor_set_home(angle_deg);
        break;
    }

    case CMD_EMERGENCY_STOP:
        motor_control_emergency_stop();
        break;

    case CMD_CLEAR_EMERGENCY_STOP:
        motor_control_clear_emergency_stop();
        break;

    case CMD_PRESET_SAVE: {
        if (len < 2 || buf[1] >= PRESET_SLOT_COUNT) {
            return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
        }
        shot_preset_t preset;
        presets_capture_current(&preset);
        if (presets_save(buf[1], &preset) != ESP_OK) {
            return BLE_ATT_ERR_UNLIKELY;
        }
        break;
    }

    case CMD_PRESET_APPLY:
        if (len < 2 || buf[1] >= PRESET_SLOT_COUNT) {
            return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
        }
        if (presets_apply(buf[1]) != ESP_OK) {
            return BLE_ATT_ERR_UNLIKELY;
        }
        break;

    case CMD_ENTER_OTA_MODE:
        // Responds to this write first (the BLE stack sends the ATT
        // response before our connection gets torn down), then a deferred
        // task switches to OTA mode so ble_service_stop() isn't called
        // from inside this GATT callback.
        xTaskCreate(enter_ota_mode_task, "enter_ota", 3072, NULL, 5, NULL);
        break;

    default:
        return BLE_ATT_ERR_UNLIKELY;
    }

    return 0;
}

static void start_advertising(void)
{
    struct ble_hs_adv_fields fields = {0};
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.name = (uint8_t *)DEVICE_NAME;
    fields.name_len = strlen(DEVICE_NAME);
    fields.name_is_complete = 1;

    int rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) {
        ESP_LOGE(TAG, "Failed to set advertisement fields; rc=%d", rc);
        return;
    }

    struct ble_gap_adv_params adv_params = {0};
    adv_params.conn_mode = BLE_GAP_CONN_MODE_UND;
    adv_params.disc_mode = BLE_GAP_DISC_MODE_GEN;

    rc = ble_gap_adv_start(s_own_addr_type, NULL, BLE_HS_FOREVER, &adv_params,
                            gap_event_handler, NULL);
    if (rc != 0) {
        ESP_LOGE(TAG, "Failed to start advertising; rc=%d", rc);
    }
}

static int gap_event_handler(struct ble_gap_event *event, void *arg)
{
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status == 0) {
            s_conn_handle = event->connect.conn_handle;
            ESP_LOGI(TAG, "Phone connected");
        } else if (!s_shutting_down) {
            start_advertising();
        }
        return 0;

    case BLE_GAP_EVENT_DISCONNECT:
        ESP_LOGW(TAG, "Phone disconnected; stopping all motors");
        s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
        s_status_subscribed = false;
        motor_control_stop_all();
        vertical_motor_jog(VERTICAL_DIR_STOP, 0);
        if (!s_shutting_down) {
            start_advertising();
        }
        return 0;

    case BLE_GAP_EVENT_ADV_COMPLETE:
        if (!s_shutting_down) {
            start_advertising();
        }
        return 0;

    case BLE_GAP_EVENT_SUBSCRIBE:
        if (event->subscribe.attr_handle == s_status_val_handle) {
            s_status_subscribed = event->subscribe.cur_notify;
        }
        return 0;

    default:
        return 0;
    }
}

static void status_notify_task(void *arg)
{
    while (1) {
        if (s_status_subscribed && s_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
            ble_gatts_chr_updated(s_status_val_handle);
        }
        vTaskDelay(pdMS_TO_TICKS(STATUS_NOTIFY_INTERVAL_MS));
    }
}

static void on_sync(void)
{
    int rc = ble_hs_util_ensure_addr(0);
    if (rc != 0) {
        ESP_LOGE(TAG, "No usable BLE address; rc=%d", rc);
        return;
    }

    rc = ble_hs_id_infer_auto(0, &s_own_addr_type);
    if (rc != 0) {
        ESP_LOGE(TAG, "Failed to infer BLE address type; rc=%d", rc);
        return;
    }

    start_advertising();
}

static void on_reset(int reason)
{
    ESP_LOGW(TAG, "BLE host reset; reason=%d", reason);
}

static void host_task(void *param)
{
    nimble_port_run();
    nimble_port_freertos_deinit();
}

esp_err_t ble_service_init(void)
{
    esp_err_t err = nimble_port_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nimble_port_init failed: %d", err);
        return err;
    }

    ble_hs_cfg.reset_cb = on_reset;
    ble_hs_cfg.sync_cb = on_sync;

    ble_svc_gap_init();
    ble_svc_gatt_init();

    int rc = ble_gatts_count_cfg(s_gatt_services);
    if (rc != 0) {
        return ESP_FAIL;
    }
    rc = ble_gatts_add_svcs(s_gatt_services);
    if (rc != 0) {
        return ESP_FAIL;
    }

    rc = ble_svc_gap_device_name_set(DEVICE_NAME);
    if (rc != 0) {
        return ESP_FAIL;
    }

    nimble_port_freertos_init(host_task);
    xTaskCreate(status_notify_task, "ble_status_notify", 3072, NULL, 4,
                &s_status_notify_task_handle);

    ESP_LOGI(TAG, "BLE service started, advertising as \"%s\"", DEVICE_NAME);
    return ESP_OK;
}

void ble_service_stop(void)
{
    // Prevents gap_event_handler from restarting advertising once we
    // disconnect/stop it below.
    s_shutting_down = true;

    if (s_status_notify_task_handle != NULL) {
        vTaskDelete(s_status_notify_task_handle);
        s_status_notify_task_handle = NULL;
    }

    if (s_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        ble_gap_terminate(s_conn_handle, BLE_ERR_REM_USER_CONN_TERM);
    }
    ble_gap_adv_stop();

    // The NimBLE host/controller are intentionally left initialized rather
    // than calling nimble_port_stop()/deinit() here: ESP32's software
    // Wi-Fi/BT coexistence (enabled automatically once both stacks are
    // compiled in) is designed to let an idle BLE stack and an active
    // Wi-Fi AP share the radio, and a full NimBLE teardown path is more
    // failure-prone to get right than simply going quiet. The device
    // reboots shortly after OTA update mode is done anyway.
    ESP_LOGW(TAG, "BLE service stopped for OTA update");
}

static void enter_ota_mode_task(void *arg)
{
    // Gives the ATT write response for CMD_ENTER_OTA_MODE a moment to go
    // out over the air before ble_service_stop() tears down the connection
    // from within this separate task (not from the GATT access callback
    // itself).
    vTaskDelay(pdMS_TO_TICKS(200));
    ota_service_enter_update_mode();
    vTaskDelete(NULL);
}
