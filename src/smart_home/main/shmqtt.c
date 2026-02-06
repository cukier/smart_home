#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "mqtt_client.h"

#include "esp_log.h"
#include "esp_wifi.h"

#include "cJSON.h"

#include "shtime.h"
#include "smart_home_sys.h"

#define TOPICS_NR (6)
#define BASE_TOPIC "/clientes/%s/oficinas/%s/elevadores/%s/%s"
#define WAIT_TIME_1_MIN (60000)

enum topics_t {
  topic_inputs,
  topic_metrics,
  topic_tele,
  topic_config,
  topic_ota,
  topic_alerts
};

typedef struct QueueMqttStr {
  char *msg;
  enum topics_t topic;
} queue_mqtt_t;

static char **Topics = NULL;
static uint64_t sequencie = 0;
static esp_mqtt_client_handle_t client = NULL;
static QueueHandle_t queue = NULL;
static shsys_t *shsys;
static SemaphoreHandle_t mqttSemphr = NULL;
static bool isConnected = false;

static const char *TAG = "shmqtt";
static const char *TOPICS_NAME[] = {"inputs", "metrics", "telemetry",
                                    "config", "ota",     "alerts"};
static const int qos[TOPICS_NR] = {
    1, // botao
    0, // metrics
    1, // tele
    0, // config
    0, // ota
    0  // alerts
};
static const int retain[TOPICS_NR] = {
    0, // botao
    0, // metrics
    0, // tele
    0, // config
    0, // ota
    0  // alerts
};

static void sendJson(const enum topics_t topic, cJSON *data) {
  cJSON *root = NULL;
  char *payload = NULL;

  if (data == NULL)
    return;

  root = cJSON_CreateObject();

  if (root != NULL) {
    cJSON_AddNumberToObject(root, "ts", sh_time_getTs());
    cJSON_AddNumberToObject(root, "seq", ++sequencie);
    cJSON_AddStringToObject(root, "ev", TOPICS_NAME[topic]);
    cJSON_AddItemToObject(root, "data", data);

    payload = cJSON_Print(root);
    cJSON_Delete(root);
  }

  if (payload != NULL) {
    queue_mqtt_t queuedPayload;

    queuedPayload.msg = payload;
    queuedPayload.topic = topic;
    xQueueSend(queue, (void *)&queuedPayload, 100);
  }
}

static char *getTopic(shsys_t *root, const enum topics_t topic) {
  if (root == NULL)
    return NULL;

  size_t topicSize = strlen(BASE_TOPIC) + strlen(TOPICS_NAME[topic]) +
                     strlen(root->device.cliente) + strlen(root->device.local) +
                     strlen(root->device.funcao) - 7;
  char *ret = calloc(topicSize, sizeof(char));

  sprintf(ret, BASE_TOPIC, root->device.cliente, root->device.local,
          root->device.funcao, TOPICS_NAME[topic]);

  return ret;
}

static void mqtt_event_handler(void *handler_args, esp_event_base_t base,
                               int32_t event_id, void *event_data) {
  esp_mqtt_event_handle_t event = event_data;
  __unused esp_mqtt_client_handle_t client = event->client;
  __unused int msg_id;

  ESP_LOGD(TAG, "Event dispatched from event loop base=%s, event_id=%" PRIi32,
           base, event_id);

  if ((esp_mqtt_event_id_t)event_id == MQTT_EVENT_CONNECTED) {
    ESP_LOGI(TAG, "MQTT_EVENT_CONNECTED");

    if (sh_take_semphr(mqttSemphr)) {
      isConnected = true;
      xSemaphoreGive(mqttSemphr);
    }
  } else if ((esp_mqtt_event_id_t)event_id == MQTT_EVENT_DISCONNECTED) {
    ESP_LOGI(TAG, "MQTT_EVENT_DISCONNECTED");

    if (sh_take_semphr(mqttSemphr)) {
      isConnected = false;
      xSemaphoreGive(mqttSemphr);
    }
  } else if ((esp_mqtt_event_id_t)event_id == MQTT_EVENT_SUBSCRIBED) {
    ESP_LOGI(TAG, "MQTT_EVENT_SUBSCRIBED, msg_id=%d, return code=0x%02x ",
             event->msg_id, (uint8_t)*event->data);
  } else if ((esp_mqtt_event_id_t)event_id == MQTT_EVENT_UNSUBSCRIBED) {
    ESP_LOGI(TAG, "MQTT_EVENT_UNSUBSCRIBED, msg_id=%d", event->msg_id);
  } else if ((esp_mqtt_event_id_t)event_id == MQTT_EVENT_PUBLISHED) {
    ESP_LOGI(TAG, "MQTT_EVENT_PUBLISHED, msg_id=%d", event->msg_id);
  } else if ((esp_mqtt_event_id_t)event_id == MQTT_EVENT_DATA) {
    ESP_LOGI(TAG, "MQTT_EVENT_DATA");
    ESP_LOGI(TAG, "TOPIC=%.*s", event->topic_len, event->topic);
    ESP_LOGI(TAG, "DATA=%.*s", event->data_len, event->data);
  } else if ((esp_mqtt_event_id_t)event_id == MQTT_EVENT_ERROR) {
    ESP_LOGI(TAG, "MQTT_EVENT_ERROR");
  } else {
    ESP_LOGI(TAG, "Other event id:%d", event->event_id);
  }
}

static void kmqtt_send(const char *msg, const enum topics_t topic) {
  if (sh_take_semphr(mqttSemphr)) {
    if (client != NULL) {
      int len = strlen(msg);
      int msg_id = esp_mqtt_client_publish(client, Topics[topic], msg, len,
                                           qos[topic], retain[topic]);

      ESP_LOGI(TAG, "sent publish, msg_id=%d %s", msg_id, Topics[topic]);
    } else {
      ESP_LOGW(TAG, "Mqtt client not initialized");
    }
  }

  xSemaphoreGive(mqttSemphr);
}

static void kmqtt_queue_task(void *pvParameters) {
  ESP_LOGI("kmqtt_queue_task", "Init...");

  for (;;) {
    queue_mqtt_t queuedMsg;
    bool conn = false;

    vTaskDelay(pdMS_TO_TICKS(200));

    if (sh_take_semphr(mqttSemphr)) {
      conn = isConnected;
      xSemaphoreGive(mqttSemphr);
    }

    if (conn) {
      while (xQueueReceive(queue, (void *)&queuedMsg, (TickType_t)100) ==
             pdPASS) {
        if (queuedMsg.msg != NULL) {
          kmqtt_send(queuedMsg.msg, queuedMsg.topic);
          free(queuedMsg.msg);
        }
      }
    }

    taskYIELD();
  }

  vTaskDelete(NULL);
}

static void sh_mqtt_tele_task(void *pvParameters) {
  ESP_LOGI("kmqtt_tele_task", "Init...");

  for (;;) {
    wifi_ap_record_t ap_info;

    vTaskDelay(pdMS_TO_TICKS(10));

    if (esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK) {
      size_t free_heap_size = heap_caps_get_free_size(MALLOC_CAP_DEFAULT);
      ESP_LOGI(TAG, "Total free heap size: %d bytes", free_heap_size);
      ESP_LOGI(TAG, "Connected to SSID: %s, RSSI: %d dBm", ap_info.ssid,
               ap_info.rssi);
      cJSON *data = cJSON_CreateObject();

      if (data != NULL) {
        cJSON_AddStringToObject(data, "ssid", (char *)ap_info.ssid);
        cJSON_AddNumberToObject(data, "rssi(dBm)", ap_info.rssi);
        cJSON_AddNumberToObject(data, "heap size(bytes)", free_heap_size);
        cJSON_AddNumberToObject(data, "TSB(ms)", esp_log_timestamp());
        sendJson(topic_tele, data);
      }
    }

    vTaskDelay(pdMS_TO_TICKS(WAIT_TIME_1_MIN));

    taskYIELD();
  }

  vTaskDelete(NULL);
}

static void sh_mqtt_buttons_task(void *pvParameters) {
  EventBits_t evtBitsLast = 0;
  ESP_LOGI("sh_mqtt_buttons_task", "Init...");

  for (;;) {
    EventBits_t evtBits = xEventGroupWaitBits(
        shsys->sys.events, ALL_INPUTS_BITS, pdFALSE, pdFALSE, (TickType_t)100);
    if (evtBits != evtBitsLast) {
      cJSON *data = cJSON_CreateObject();

      evtBitsLast = evtBits;

      if (data != NULL) {
        cJSON_AddBoolToObject(data, "I0", evtBits & SH_I0);
        cJSON_AddBoolToObject(data, "I1", evtBits & SH_I1);
        cJSON_AddBoolToObject(data, "I2", evtBits & SH_I2);
        cJSON_AddBoolToObject(data, "I3", evtBits & SH_I3);
        sendJson(topic_inputs, data);
      }
    }

    taskYIELD();
  }

  vTaskDelete(NULL);
}

void sh_mqtt_init(void *pvParameters) {
  TaskHandle_t mqttQueueTaskHandle = NULL;
  TaskHandle_t mqttTeleTaskHandle = NULL;
  TaskHandle_t mqttButonsTaskHandle = NULL;

  if (client == NULL) {
    shsys = (shsys_t *)pvParameters;
    Topics = calloc(TOPICS_NR, sizeof(char *));

    for (int i = 0; i < TOPICS_NR; ++i) {
      Topics[i] = getTopic(shsys, (enum topics_t)i);
    }

    queue = xQueueCreate(100, sizeof(queue_mqtt_t));
    configASSERT(queue != NULL);

    mqttSemphr = xSemaphoreCreateMutex();
    configASSERT(mqttSemphr);
    xSemaphoreGive(mqttSemphr);

    const esp_mqtt_client_config_t mqtt_cfg = {
        .network.timeout_ms = 200,
        .session.protocol_ver = MQTT_PROTOCOL_V_3_1,
        .session.keepalive = 120,
        .broker.address.uri = CONFIG_MQTT_BROKER_URI,
    };

    client = esp_mqtt_client_init(&mqtt_cfg);
    esp_mqtt_client_register_event(client, ESP_EVENT_ANY_ID, mqtt_event_handler,
                                   NULL);
    esp_mqtt_client_start(client);

    xTaskCreatePinnedToCore(kmqtt_queue_task, "kmqtt_queue_task", 2048,
                            pvParameters, 5, &mqttQueueTaskHandle, 1);
    xTaskCreatePinnedToCore(sh_mqtt_tele_task, "kmqtt_tele_task", 2048,
                            pvParameters, 5, &mqttTeleTaskHandle, 1);
    xTaskCreatePinnedToCore(sh_mqtt_buttons_task, "sh_mqtt_buttons_task", 2048,
                            pvParameters, 5, &mqttButonsTaskHandle, 1);
  }
}