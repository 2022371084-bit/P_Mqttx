#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_err.h"
#include "driver/touch_pad.h"
#include "mqtt_client.h"
#include "esp_event.h"
#include "nvs_flash.h"
#include "esp_tls.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "esp_spiffs.h"
#include "esp_crt_bundle.h"   // <- IMPORTANTE

#define WIFI_SSID "David"
#define WIFI_PASS "123456789"

#define TOUCH_UP     TOUCH_PAD_NUM7   // GPIO27
#define TOUCH_DOWN   TOUCH_PAD_NUM8   // GPIO33
#define TOUCH_LEFT   TOUCH_PAD_NUM9   // GPIO32
#define TOUCH_RIGHT  TOUCH_PAD_NUM5   // GPIO12

#define TOUCH_THRESHOLD_PERCENT 90
#define MQTT_URI  "mqtts://q9e1906f.ala.us-east-1.emqxsl.com:8883"
#define MQTT_USER "Davee"
#define MQTT_PASS "12345678"
#define MQTT_TOPIC "esp32/touch"

static const char *TAG = "ESP32_TOUCH_MQTT";

uint16_t base_up, base_down, base_left, base_right;
uint16_t th_up, th_down, th_left, th_right;
esp_mqtt_client_handle_t client;

/* ---------- WIFI ---------- */
static void wifi_event_handler(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data) {
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ESP_LOGI(TAG, "WiFi conectado correctamente ✅");
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        ESP_LOGW(TAG, "WiFi desconectado ⚠️ Reintentando...");
        esp_wifi_connect();
    }
}

static void wifi_init(void) {
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL));

    wifi_config_t wifi_config = {
        .sta = { .ssid = WIFI_SSID, .password = WIFI_PASS },
    };

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));
    ESP_ERROR_CHECK(esp_wifi_start());

    ESP_LOGI(TAG, "Conectando a WiFi: %s...", WIFI_SSID);
}

/* ---------- MQTT ---------- */
static void mqtt_event_handler(void *handler_args, esp_event_base_t base, int32_t event_id, void *event_data) {
    switch ((esp_mqtt_event_id_t)event_id) {
        case MQTT_EVENT_CONNECTED:
            ESP_LOGI(TAG, "Conectado al broker MQTT ✅");
            break;
        case MQTT_EVENT_DISCONNECTED:
            ESP_LOGW(TAG, "Desconectado del broker MQTT ⚠️");
            break;
        default: break;
    }
}

static void mqtt_start(void) {
    esp_mqtt_client_config_t mqtt_cfg = {
        .broker.address.uri = MQTT_URI,
        .credentials.username = MQTT_USER,
        .credentials.authentication.password = MQTT_PASS,

        // 🔒 Usa el bundle de CAs del ESP-IDF (sin archivos en SPIFFS)
        .broker.verification.crt_bundle_attach = esp_crt_bundle_attach,
    };

    client = esp_mqtt_client_init(&mqtt_cfg);
    esp_mqtt_client_register_event(client, ESP_EVENT_ANY_ID, mqtt_event_handler, NULL);
    esp_mqtt_client_start(client);
}

/* ---------- TOUCH ---------- */
static void calibrate(touch_pad_t pad, uint16_t *base, uint16_t *th) {
    uint32_t sum = 0; uint16_t val;
    for (int i = 0; i < 10; i++) { touch_pad_read_filtered(pad, &val); sum += val; vTaskDelay(pdMS_TO_TICKS(50)); }
    *base = sum / 10;
    *th = (*base * TOUCH_THRESHOLD_PERCENT) / 100;
}

/* ---------- SPIFFS (solo si lo usas para otras cosas) ---------- */
static void init_fs(void) {
    esp_vfs_spiffs_conf_t conf = {
        .base_path = "/spiffs",
        .partition_label = NULL,
        .max_files = 3,
        .format_if_mount_failed = true
    };
    ESP_ERROR_CHECK(esp_vfs_spiffs_register(&conf));
    ESP_LOGI(TAG, "Sistema SPIFFS montado correctamente");
}

/* ---------- MAIN ---------- */
void app_main(void) {
    ESP_ERROR_CHECK(nvs_flash_init());
    wifi_init();

    // SPIFFS ya no es necesario para TLS, pero lo dejamos si guardas otras cosas
    init_fs();

    ESP_ERROR_CHECK(touch_pad_init());
    touch_pad_filter_start(10);
    touch_pad_config(TOUCH_UP, 0);
    touch_pad_config(TOUCH_DOWN, 0);
    touch_pad_config(TOUCH_LEFT, 0);
    touch_pad_config(TOUCH_RIGHT, 0);

    vTaskDelay(pdMS_TO_TICKS(1500));
    ESP_LOGI(TAG, "Calibrando sensores...");
    calibrate(TOUCH_UP, &base_up, &th_up);
    calibrate(TOUCH_DOWN, &base_down, &th_down);
    calibrate(TOUCH_LEFT, &base_left, &th_left);
    calibrate(TOUCH_RIGHT, &base_right, &th_right);

    mqtt_start();

    uint16_t val_up, val_down, val_left, val_right;
    char msg[64];

    while (1) {
        touch_pad_read_filtered(TOUCH_UP, &val_up);
        touch_pad_read_filtered(TOUCH_DOWN, &val_down);
        touch_pad_read_filtered(TOUCH_LEFT, &val_left);
        touch_pad_read_filtered(TOUCH_RIGHT, &val_right);

        if (val_up < th_up) {
            snprintf(msg, sizeof(msg), "{\"direction\":\"UP\"}");
            esp_mqtt_client_publish(client, MQTT_TOPIC, msg, 0, 1, 0);
            ESP_LOGI(TAG, "UP -> enviado");
        } else if (val_down < th_down) {
            snprintf(msg, sizeof(msg), "{\"direction\":\"DOWN\"}");
            esp_mqtt_client_publish(client, MQTT_TOPIC, msg, 0, 1, 0);
            ESP_LOGI(TAG, "DOWN -> enviado");
        } else if (val_left < th_left) {
            snprintf(msg, sizeof(msg), "{\"direction\":\"LEFT\"}");
            esp_mqtt_client_publish(client, MQTT_TOPIC, msg, 0, 1, 0);
            ESP_LOGI(TAG, "LEFT -> enviado");
        } else if (val_right < th_right) {
            snprintf(msg, sizeof(msg), "{\"direction\":\"RIGHT\"}");
            esp_mqtt_client_publish(client, MQTT_TOPIC, msg, 0, 1, 0);
            ESP_LOGI(TAG, "RIGHT -> enviado");
        }

        vTaskDelay(pdMS_TO_TICKS(300));
    }
}
