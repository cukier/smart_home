#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "mqtt_client.h"

#include "esp_log.h"

static const char *TAG = "shmqtt";

static esp_mqtt_client_handle_t client = NULL;

static void mqtt_event_handler(void *handler_args, esp_event_base_t base,
                               int32_t event_id, void *event_data) {
  esp_mqtt_event_handle_t event = event_data;
  __unused esp_mqtt_client_handle_t client = event->client;
  __unused int msg_id;

  ESP_LOGD(TAG, "Event dispatched from event loop base=%s, event_id=%" PRIi32,
           base, event_id);

  if ((esp_mqtt_event_id_t)event_id == MQTT_EVENT_CONNECTED) {
    ESP_LOGI(TAG, "MQTT_EVENT_CONNECTED");
  } else if ((esp_mqtt_event_id_t)event_id == MQTT_EVENT_DISCONNECTED) {
    ESP_LOGI(TAG, "MQTT_EVENT_DISCONNECTED");
  } else if ((esp_mqtt_event_id_t)event_id == MQTT_EVENT_SUBSCRIBED) {
    ESP_LOGI(TAG, "MQTT_EVENT_SUBSCRIBED, msg_id=%d, return code=0x%02x ",
             event->msg_id, (uint8_t)*event->data);
  } else if ((esp_mqtt_event_id_t)event_id == MQTT_EVENT_UNSUBSCRIBED) {
    ESP_LOGI(TAG, "MQTT_EVENT_UNSUBSCRIBED, msg_id=%d", event->msg_id);
  } else if ((esp_mqtt_event_id_t)event_id == MQTT_EVENT_PUBLISHED) {
    ESP_LOGI(TAG, "MQTT_EVENT_PUBLISHED, msg_id=%d", event->msg_id);
  } else if ((esp_mqtt_event_id_t)event_id == MQTT_EVENT_DATA) {
    ESP_LOGI(TAG, "MQTT_EVENT_DATA");
    ESP_LOGI(TAG,"TOPIC=%.*s", event->topic_len, event->topic);
    ESP_LOGI(TAG,"DATA=%.*s", event->data_len, event->data);
  } else if ((esp_mqtt_event_id_t)event_id == MQTT_EVENT_ERROR) {
    ESP_LOGI(TAG, "MQTT_EVENT_ERROR");
  } else {
    ESP_LOGI(TAG, "Other event id:%d", event->event_id);
  }
}

void sh_mqtt_task(void *pvParameters) {
  const esp_mqtt_client_config_t mqtt_cfg = {
      .broker = {.address.uri = CONFIG_MQTT_BROKER_URI},
  };

  client = esp_mqtt_client_init(&mqtt_cfg);
  esp_mqtt_client_register_event(client, ESP_EVENT_ANY_ID, mqtt_event_handler,
                                 NULL);
  esp_mqtt_client_start(client);
}