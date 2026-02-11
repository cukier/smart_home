#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"

#include "esp_err.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_sntp.h"
#include "esp_wifi.h"

#include "lwip/ip_addr.h"

#include "smart_home_sys.h"

static esp_netif_t *netif = NULL;

static const char *TAG = "wifi";

static EventGroupHandle_t events = NULL;

static void sh_wifi_event_handler(void *arg, esp_event_base_t event_base,
                                 int32_t event_id, void *event_data) {
  if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
    esp_wifi_connect();
  } else if (event_base == WIFI_EVENT &&
             event_id == WIFI_EVENT_STA_DISCONNECTED) {
    esp_wifi_connect();
    ESP_LOGI(TAG, "retry to connect to the AP");
    ESP_LOGI(TAG, "connect to the AP fail");
    xEventGroupSetBits(events, SH_WIFI_OFF);
  } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
    ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
    ESP_LOGI(TAG, "got ip:" IPSTR, IP2STR(&event->ip_info.ip));
    xEventGroupSetBits(events, SH_WIFI_ON);
  }
}

void shCommDeinit() {
  ESP_ERROR_CHECK(esp_wifi_stop());
  ESP_ERROR_CHECK(esp_event_handler_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                               &sh_wifi_event_handler));
  ESP_ERROR_CHECK(esp_event_handler_unregister(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                               &sh_wifi_event_handler));
  esp_netif_destroy_default_wifi(netif);
  ESP_ERROR_CHECK(esp_wifi_deinit());

  esp_err_t err = esp_netif_deinit();
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Failed to deinitialize netif: %s", esp_err_to_name(err));
  }

  ESP_ERROR_CHECK(esp_event_loop_delete_default());
  ESP_LOGI(TAG, "Deinit...");
}

void shCommInit(void *pvParameters) {
  events = ((shsys_t *)pvParameters)->sys.events;

  ESP_ERROR_CHECK(esp_netif_init());
  ESP_ERROR_CHECK(esp_event_loop_create_default());
  netif = esp_netif_create_default_wifi_sta();
  configASSERT(netif != NULL);

  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  ESP_ERROR_CHECK(esp_wifi_init(&cfg));

  esp_event_handler_instance_t instance_any_id;
  esp_event_handler_instance_t instance_got_ip;
  ESP_ERROR_CHECK(esp_event_handler_instance_register(
      WIFI_EVENT, ESP_EVENT_ANY_ID, &sh_wifi_event_handler, NULL,
      &instance_any_id));
  ESP_ERROR_CHECK(esp_event_handler_instance_register(
      IP_EVENT, IP_EVENT_STA_GOT_IP, &sh_wifi_event_handler, NULL,
      &instance_got_ip));

  wifi_config_t wifi_config = {
      .sta = {.threshold.authmode = WIFI_AUTH_WPA_WPA2_PSK,
              .ssid = CONFIG_WIFI_SSID,
              .password = CONFIG_WIFI_PASSWORD},
  };

  ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
  ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));
  ESP_ERROR_CHECK(esp_wifi_start());

  ESP_LOGI(TAG, "Init...");
}