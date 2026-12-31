#include "ota_service.h"

#include <string.h>

#include "ble_service.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_ota_ops.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "motor_control.h"

static const char *TAG = "ota_service";

#define OTA_AP_SSID "BallMachine-Update"
// TODO: change this for your deployment; anyone who knows it can flash new
// firmware while the device is in update mode.
#define OTA_AP_PASSWORD "ballmachine"
#define OTA_AP_CHANNEL 1
#define OTA_AP_MAX_CONN 1
#define OTA_REBOOT_DELAY_MS 1000
#define OTA_WRITE_CHUNK_SIZE 1024

static const char s_upload_page[] =
    "<!DOCTYPE html><html><head><title>Ball Machine OTA Update</title>"
    "<meta name='viewport' content='width=device-width, initial-scale=1'>"
    "</head>"
    "<body style='font-family:sans-serif;max-width:480px;margin:2em auto;"
    "padding:0 1em'>"
    "<h2>Ball Machine Firmware Update</h2>"
    "<p>Select a ball_machine.bin file and press Upload. Do not power off "
    "the device until it finishes and reboots.</p>"
    "<input type='file' id='f'><br><br>"
    "<button onclick='upload()'>Upload</button> "
    "<button onclick=\"location.href='/cancel'\">"
    "Cancel (reboot without updating)</button>"
    "<p id='status'></p>"
    "<script>"
    "function upload(){"
    "var f=document.getElementById('f').files[0];"
    "if(!f){alert('Choose a file first');return;}"
    "document.getElementById('status').innerText='Uploading...';"
    "fetch('/update',{method:'POST',body:f})"
    ".then(function(r){return r.text();})"
    ".then(function(t){document.getElementById('status').innerText=t;})"
    ".catch(function(e){"
    "document.getElementById('status').innerText='Upload failed: '+e;});"
    "}"
    "</script></body></html>";

static httpd_handle_t s_httpd;

static void reboot_task(void *arg)
{
    vTaskDelay(pdMS_TO_TICKS(OTA_REBOOT_DELAY_MS));
    esp_restart();
}

// Reboots shortly after returning from an HTTP handler, so the response
// (success or cancel message) reaches the browser before the device resets.
static void schedule_reboot(void)
{
    xTaskCreate(reboot_task, "ota_reboot", 2048, NULL, 5, NULL);
}

static esp_err_t index_get_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, s_upload_page, sizeof(s_upload_page) - 1);
}

static esp_err_t cancel_get_handler(httpd_req_t *req)
{
    httpd_resp_sendstr(req, "Rebooting without updating...");
    schedule_reboot();
    return ESP_OK;
}

static esp_err_t update_post_handler(httpd_req_t *req)
{
    if (req->content_len == 0) {
        httpd_resp_set_status(req, "400 Bad Request");
        httpd_resp_sendstr(req, "Empty upload.");
        return ESP_OK;
    }

    const esp_partition_t *update_partition =
        esp_ota_get_next_update_partition(NULL);
    if (update_partition == NULL) {
        ESP_LOGE(TAG, "No OTA update partition available");
        httpd_resp_set_status(req, "500 Internal Server Error");
        httpd_resp_sendstr(req, "No OTA partition available.");
        return ESP_OK;
    }

    esp_ota_handle_t ota_handle;
    esp_err_t err =
        esp_ota_begin(update_partition, OTA_SIZE_UNKNOWN, &ota_handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_begin failed: %s", esp_err_to_name(err));
        httpd_resp_set_status(req, "500 Internal Server Error");
        httpd_resp_sendstr(req, "Failed to begin OTA update.");
        return ESP_OK;
    }

    char buf[OTA_WRITE_CHUNK_SIZE];
    size_t remaining = req->content_len;
    while (remaining > 0) {
        size_t to_read = remaining < sizeof(buf) ? remaining : sizeof(buf);
        int received = httpd_req_recv(req, buf, to_read);
        if (received <= 0) {
            if (received == HTTPD_SOCK_ERR_TIMEOUT) {
                continue; // retry on timeout
            }
            ESP_LOGE(TAG, "httpd_req_recv failed: %d", received);
            esp_ota_abort(ota_handle);
            httpd_resp_set_status(req, "400 Bad Request");
            httpd_resp_sendstr(req, "Upload interrupted.");
            return ESP_OK;
        }

        err = esp_ota_write(ota_handle, buf, (size_t)received);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "esp_ota_write failed: %s", esp_err_to_name(err));
            esp_ota_abort(ota_handle);
            httpd_resp_set_status(req, "500 Internal Server Error");
            httpd_resp_sendstr(req, "Failed to write firmware image.");
            return ESP_OK;
        }
        remaining -= (size_t)received;
    }

    err = esp_ota_end(ota_handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_end failed: %s", esp_err_to_name(err));
        httpd_resp_set_status(req, "400 Bad Request");
        httpd_resp_sendstr(req, err == ESP_ERR_OTA_VALIDATE_FAILED
                                     ? "Firmware image failed validation."
                                     : "Failed to finalize firmware image.");
        return ESP_OK;
    }

    err = esp_ota_set_boot_partition(update_partition);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_set_boot_partition failed: %s",
                 esp_err_to_name(err));
        httpd_resp_set_status(req, "500 Internal Server Error");
        httpd_resp_sendstr(req, "Failed to select new firmware for boot.");
        return ESP_OK;
    }

    ESP_LOGI(TAG, "OTA update written successfully; rebooting");
    httpd_resp_sendstr(req, "Update successful. Rebooting...");
    schedule_reboot();
    return ESP_OK;
}

static esp_err_t start_http_server(void)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size = 8192; // OTA write loop needs more than the 4K default
    config.uri_match_fn = httpd_uri_match_wildcard;

    esp_err_t err = httpd_start(&s_httpd, &config);
    if (err != ESP_OK) {
        return err;
    }

    static const httpd_uri_t index_uri = {
        .uri = "/", .method = HTTP_GET, .handler = index_get_handler,
    };
    static const httpd_uri_t cancel_uri = {
        .uri = "/cancel", .method = HTTP_GET, .handler = cancel_get_handler,
    };
    static const httpd_uri_t update_uri = {
        .uri = "/update", .method = HTTP_POST, .handler = update_post_handler,
    };
    httpd_register_uri_handler(s_httpd, &index_uri);
    httpd_register_uri_handler(s_httpd, &cancel_uri);
    httpd_register_uri_handler(s_httpd, &update_uri);
    return ESP_OK;
}

static esp_err_t start_wifi_ap(void)
{
    esp_err_t err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }
    esp_netif_create_default_wifi_ap();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    err = esp_wifi_init(&cfg);
    if (err != ESP_OK) {
        return err;
    }

    wifi_config_t ap_config = {
        .ap = {
            .ssid = OTA_AP_SSID,
            .ssid_len = strlen(OTA_AP_SSID),
            .channel = OTA_AP_CHANNEL,
            .password = OTA_AP_PASSWORD,
            .max_connection = OTA_AP_MAX_CONN,
            .authmode = WIFI_AUTH_WPA2_PSK,
        },
    };

    err = esp_wifi_set_mode(WIFI_MODE_AP);
    if (err != ESP_OK) {
        return err;
    }
    err = esp_wifi_set_config(WIFI_IF_AP, &ap_config);
    if (err != ESP_OK) {
        return err;
    }
    return esp_wifi_start();
}

void ota_service_init(void)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t state;
    if (esp_ota_get_state_partition(running, &state) == ESP_OK &&
        state == ESP_OTA_IMG_PENDING_VERIFY) {
        // Reaching this call means NVS, motors, vertical motor, presets, and
        // BLE all initialized without crashing or hanging, so treat this
        // image as good. Otherwise the bootloader will roll back to the
        // previous slot on the next boot.
        esp_ota_mark_app_valid_cancel_rollback();
        ESP_LOGI(TAG, "New firmware confirmed valid after OTA update");
    }
}

esp_err_t ota_service_enter_update_mode(void)
{
    ESP_LOGW(TAG, "Entering OTA update mode: stopping motors and BLE");
    motor_control_emergency_stop();
    ble_service_stop();

    esp_err_t err = start_wifi_ap();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start Wi-Fi AP: %s", esp_err_to_name(err));
        return err;
    }

    err = start_http_server();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start HTTP server: %s", esp_err_to_name(err));
        return err;
    }

    ESP_LOGW(TAG,
             "OTA update mode ready: connect to Wi-Fi \"%s\" and browse to "
             "http://192.168.4.1/",
             OTA_AP_SSID);
    return ESP_OK;
}
