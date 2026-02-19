#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "shcomm.h"
#include "shheartbeat.h"
#include "shinput.h"
#include "shmqtt.h"
#include "shtime.h"
#include "smart_home_sys.h"

#include "nvs_flash.h"

#include "esp_log.h"
#include "esp_spiffs.h"

#include "uuid.h"

#include <cJSON.h>
#include <string.h>

#define FILE_NAME "/spiffs/sys.txt"

static const char *TAG = "smart_home";

static esp_err_t shSpiffsInit() {
  esp_vfs_spiffs_conf_t conf = {.base_path = "/spiffs",
                                .partition_label = NULL,
                                .max_files = 5,
                                .format_if_mount_failed = true};

  esp_err_t ret = esp_vfs_spiffs_register(&conf);

  if (ret != ESP_OK) {
    if (ret == ESP_FAIL) {
      ESP_LOGE(TAG, "Failed to mount or format filesystem");
    } else if (ret == ESP_ERR_NOT_FOUND) {
      ESP_LOGE(TAG, "Failed to find SPIFFS partition");
    } else {
      ESP_LOGE(TAG, "Failed to initialize SPIFFS (%s)", esp_err_to_name(ret));
    }
    return ESP_FAIL;
  }

  size_t total = 0, used = 0;
  ret = esp_spiffs_info(conf.partition_label, &total, &used);

  if (ret != ESP_OK) {
    ESP_LOGE(TAG,
             "Failed to get SPIFFS partition information (%s). Formatting...",
             esp_err_to_name(ret));
    esp_spiffs_format(conf.partition_label);
    return ESP_FAIL;
  } else {
    ESP_LOGI(TAG, "Partition size: total: %d, used: %d", total, used);
  }

  ESP_LOGI(TAG, "Performing SPIFFS_check().");
  vTaskDelay(10);
  ret = esp_spiffs_check(conf.partition_label);

  if (ret != ESP_OK) {
    ESP_LOGE(TAG, "SPIFFS_check() failed (%s)", esp_err_to_name(ret));
    return ESP_FAIL;
  } else {
    ESP_LOGI(TAG, "SPIFFS_check() successful");
  }

  return ESP_OK;
}

static esp_err_t shSaveFile(char *str) {
  if (str == NULL)
    return ESP_FAIL;

  ESP_LOGI(TAG, "Saving: %s", str);

  FILE *fptr = fopen(FILE_NAME, "w");

  if (fptr == NULL) {
    return ESP_FAIL;
  }

  fprintf(fptr, "%s", str);
  fclose(fptr);

  return ESP_OK;
}

static esp_err_t shLoadFile(char *str, int len) {
  if (str == NULL)
    return ESP_FAIL;

  FILE *fptr = fopen(FILE_NAME, "r");

  if (fptr == NULL)
    return ESP_FAIL;

  fgets(str, len, fptr);
  fclose(fptr);

  ESP_LOGI(TAG, "Loaded: %s", str);

  return ESP_OK;
}

static shsys_t *shSysInit() {
  shsys_t *shsys = (shsys_t *)calloc(1, sizeof(shsys_t));
  configASSERT(shsys != NULL);

  shsys->sys.events = xEventGroupCreate();
  configASSERT(shsys->sys.events != NULL);
  shsys->sys.semphr = xSemaphoreCreateMutex();
  configASSERT(shsys->sys.semphr != NULL);

  shsys->comm.ssid = (char *)calloc(128, sizeof(char));
  configASSERT(shsys->comm.ssid != NULL);
  strcpy(shsys->comm.ssid, SSID_KEY);
  shsys->comm.pass = (char *)calloc(128, sizeof(char));
  configASSERT(shsys->comm.pass != NULL);
  strcpy(shsys->comm.pass, PASS_KEY);
  shsys->comm.broker = (char *)calloc(128, sizeof(char));
  configASSERT(shsys->comm.broker != NULL);
  strcpy(shsys->comm.broker, BROKER_KEY);
  shsys->comm.ip = (char *)calloc(20, sizeof(char));
  configASSERT(shsys->comm.ip != NULL);
  strcpy(shsys->comm.ip, IP_KEY);

  return shsys;
}

static char *shToJson(const shsys_t *sys) {
  if (sys == NULL)
    return NULL;

  cJSON *root = cJSON_CreateObject();
  cJSON *dev = cJSON_CreateObject();
  cJSON *comm = cJSON_CreateObject();

  if ((root == NULL) || (dev == NULL) || (comm == NULL))
    return NULL;

  cJSON_AddStringToObject(dev, UUID_KEY, sys->device.uuid);
  cJSON_AddItemToObject(root, DEVICE_KEY, dev);
  cJSON_AddStringToObject(comm, SSID_KEY, sys->comm.ssid);
  cJSON_AddStringToObject(comm, PASS_KEY, sys->comm.pass);
  cJSON_AddStringToObject(comm, BROKER_KEY, sys->comm.broker);
  cJSON_AddItemToObject(root, COMM_KEY, comm);

  char *ret = cJSON_PrintUnformatted(root);

  cJSON_Delete(root);

  return ret;
}

static shsys_t *shLoadSystem() {
  shsys_t *ret = NULL;
  char str[1024] = {0};
  esp_err_t err = shLoadFile(str, 1024);

  if (err != ESP_OK)
    return NULL;

  cJSON *root = cJSON_Parse(str);

  if (root == NULL)
    return NULL;

  cJSON *dev = cJSON_GetObjectItem(root, DEVICE_KEY);
  cJSON *uuid = cJSON_GetObjectItem(dev, UUID_KEY);
  cJSON *com = cJSON_GetObjectItem(root, COMM_KEY);
  cJSON *ssid = cJSON_GetObjectItem(com, SSID_KEY);
  cJSON *pass = cJSON_GetObjectItem(com, PASS_KEY);
  cJSON *broker = cJSON_GetObjectItem(com, BROKER_KEY);

  bool ok = true;

  ok &= (uuid != NULL) && (cJSON_IsString(uuid));
  ok &= (ssid != NULL) && (cJSON_IsString(ssid));
  ok &= (pass != NULL) && (cJSON_IsString(pass));
  ok &= (broker != NULL) && (cJSON_IsString(broker));

  if (ok) {
    ret = shSysInit();
    strcpy(ret->comm.ssid, ssid->valuestring);
    strcpy(ret->comm.pass, pass->valuestring);
    strcpy(ret->comm.broker, broker->valuestring);
    ret->device.uuid = (char *)calloc(50, sizeof(char));
    configASSERT(ret->device.uuid != NULL);
    strcpy((char *)ret->device.uuid, uuid->valuestring);
  }

  return ret;
}

static esp_err_t shSaveSys(const shsys_t *sys) {
  if (sys == NULL)
    return ESP_FAIL;

  char *new = shToJson(sys);

  if (sys == NULL)
    return ESP_FAIL;

  shSaveFile(new);
  free(new);

  return ESP_OK;
}

const char *shGenerateUuid() {
  ESP_LOGI(TAG, "Generating UUID...");

  uint32_t seed1 = random();
  uint32_t seed2 = random();

  uuid_init();
  uuid_set_mode(UUID_MODE_RANDOM);
  uuid_seed(seed1, seed2);
  uuid_set_mode(UUID_MODE_VARIANT4);

  return uuid_generate();
}

void app_main(void) {
  TaskHandle_t InputTaskHandle = NULL;
  TaskHandle_t HeartBeatTaskHandle = NULL;

  ESP_ERROR_CHECK(nvs_flash_init());
  ESP_ERROR_CHECK(shSpiffsInit());

  shsys_t *shsys = shLoadSystem();

  if (shsys == NULL) {
    shsys = shSysInit();
    shsys->device.uuid = shGenerateUuid();
    shSaveSys(shsys);
  }

  if (sh_take_semphr(shsys->sys.semphr)) {
    shsys->comm.wifiType =
        (strcmp(shsys->comm.ssid, SSID_KEY) == 0) ? sh_ap_mode : sh_sta_mode;
    xSemaphoreGive(shsys->sys.semphr);
  }

  sh_comm_init((void *)shsys);

  xTaskCreatePinnedToCore(sh_input_task, "sh_input_task", 4096, (void *)shsys,
                          5, &InputTaskHandle, 0);
  xTaskCreatePinnedToCore(sh_heartbeat_task, "sh_heartbeat_task", 4096,
                          (void *)shsys, 5, &HeartBeatTaskHandle, 0);

  ESP_LOGI(TAG, "Init...");

  for (;;) {
    EventBits_t bits =
        xEventGroupWaitBits(shsys->sys.events, (ALL_WIFI_BITS | SH_SAVE_BIT),
                            pdTRUE, pdFALSE, (TickType_t)100);

    if (bits & SH_WIFI_ON) {
      ESP_LOGI(TAG, "Wifi conectado");
      sh_time_init(shsys);
    } else if (bits & SH_TIME_ON) {
      ESP_LOGI(TAG, "Data atualizada");
      sh_mqtt_init(shsys);
    } else if (bits & SH_WIFI_OFF) {
      ESP_LOGI(TAG, "Wifi desconectado");
      sh_time_deinit();
    } else if (bits & SH_SAVE_BIT) {
      ESP_LOGI(TAG, "Salvando systema");
      shsys_t _sys = {0};

      if (shTakeSemphr(shsys->sys.semphr)) {
        memcpy(&_sys, shsys, sizeof(shsys_t));
        xSemaphoreGive(shsys->sys.semphr);
      }

      shSaveSys(&_sys);
      esp_restart();
    }

    taskYIELD();
  }

  vTaskDelete(NULL);
}