/*
 * comm.c
 *
 *  Created on: Aug 16, 2024
 *      Author: cukier
 */

#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"

#include "esp_check.h"
#include "esp_chip_info.h"
#include "esp_err.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_sntp.h"
#include "esp_vfs.h"
#include "esp_wifi.h"

#include "lwip/apps/netbiosns.h"
#include "lwip/ip_addr.h"

#include "mdns.h"

#include "cJSON.h"

#include "include/shtime.h"
#include "include/smart_home_sys.h"

#define WIFI_SSID "SmatHome"
#define MDNS_INSTANCE "dashboard web server"
#define MDNS_HOST_NAME "smarthome"

#define FILE_PATH_MAX (ESP_VFS_PATH_MAX + 128)
#define SCRATCH_BUFSIZE (10240)

typedef struct rest_server_context {
  char base_path[ESP_VFS_PATH_MAX + 1];
  char scratch[SCRATCH_BUFSIZE];
} rest_server_context_t;

static shsys_t *shSys = NULL;
static esp_netif_t *netif = NULL;

static const char *TAG = "wifi";

static void sh_wifi_event_handler(void *arg, esp_event_base_t event_base,
                                  int32_t event_id, void *event_data) {
  if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
    esp_wifi_connect();
  } else if (event_base == WIFI_EVENT &&
             event_id == WIFI_EVENT_STA_DISCONNECTED) {
    esp_wifi_connect();
    ESP_LOGI(TAG, "retry to connect to the AP");
    xEventGroupSetBits(shSys->sys.events, SH_WIFI_OFF);
    ESP_LOGI(TAG, "connect to the AP fail");
  } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
    ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
    ESP_LOGI(TAG, "got ip:" IPSTR, IP2STR(&event->ip_info.ip));

    if (sh_take_semphr(shSys->sys.semphr)) {
      sprintf(shSys->comm.ip, IPSTR, IP2STR(&event->ip_info.ip));
      xSemaphoreGive(shSys->sys.semphr);
    }

    xEventGroupSetBits(shSys->sys.events, SH_WIFI_ON);
  }
}

static void sh_initialise_mdns(void) {
  mdns_init();
  mdns_hostname_set(MDNS_HOST_NAME);
  mdns_instance_name_set(MDNS_INSTANCE);

  mdns_txt_item_t serviceTxtData[] = {{"chip", CONFIG_IDF_TARGET},
                                      {"path", "/"}};

  ESP_ERROR_CHECK(
      mdns_service_add("ESP32-WebServer", "_http", "_tcp", 80, serviceTxtData,
                       sizeof(serviceTxtData) / sizeof(serviceTxtData[0])));
}

void sh_comm_deinit() {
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

  shSys = NULL;
  ESP_LOGI(TAG, "Deinit...");
}

static esp_err_t sh_system_info_get_handler(httpd_req_t *req) {
  size_t free_heap_size = 0;
  esp_chip_info_t chip_info = {0};
  wifi_ap_record_t ap_info = {0};
  char ts[30] = {0};
  cJSON *root = cJSON_CreateObject();

  esp_chip_info(&chip_info);
  esp_wifi_sta_get_ap_info(&ap_info);
  sprintf(ts, "%llu", sh_time_getTs());
  free_heap_size = heap_caps_get_free_size(MALLOC_CAP_DEFAULT);

  cJSON_AddStringToObject(root, "chip", CONFIG_IDF_TARGET);
  cJSON_AddStringToObject(root, "idf_version", IDF_VER);
  cJSON_AddNumberToObject(root, "cores", chip_info.cores);
  cJSON_AddNumberToObject(root, "app version", CONFIG_BOOTLOADER_PROJECT_VER);
  cJSON_AddStringToObject(root, "ts", ts);
  cJSON_AddStringToObject(root, "ssid", (char *)ap_info.ssid);
  cJSON_AddNumberToObject(root, "rssi (dBm)", ap_info.rssi);
  cJSON_AddNumberToObject(root, "free heap size (kb)",
                          (double)free_heap_size / 1024);
  cJSON_AddNumberToObject(root, "TSB(hrs)",
                          (double)esp_log_timestamp() / 3600000);

  if (sh_take_semphr(shSys->sys.semphr)) {
    cJSON_AddStringToObject(root, "uuid", shSys->device.uuid);
    cJSON_AddStringToObject(root, "ip", shSys->comm.ip);
    cJSON_AddStringToObject(root, "mqtt",
                            shSys->sys.mqtt ? "online" : "offline");
    cJSON_AddStringToObject(root, "time",
                            shSys->sys.time ? "online" : "offline");
    xSemaphoreGive(shSys->sys.semphr);
  }

  const char *sys_info = cJSON_Print(root);

  httpd_resp_set_type(req, "application/json");
  httpd_resp_sendstr(req, sys_info);
  free((void *)sys_info);
  cJSON_Delete(root);

  return ESP_OK;
}

static esp_err_t sh_config_post_handler(httpd_req_t *req) {
  int total_len = req->content_len;
  int cur_len = 0;
  char *buf = ((rest_server_context_t *)(req->user_ctx))->scratch;
  int received = 0;

  if (total_len >= SCRATCH_BUFSIZE) {
    /* Respond with 500 Internal Server Error */
    httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                        "content too long");
    return ESP_FAIL;
  }

  while (cur_len < total_len) {
    received = httpd_req_recv(req, buf + cur_len, total_len);

    if (received <= 0) {
      /* Respond with 500 Internal Server Error */
      httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                          "Failed to post control value");
      return ESP_FAIL;
    }

    cur_len += received;
  }

  buf[total_len] = '\0';

  ESP_LOGI(TAG, "buf %s", buf);
  ESP_LOGI(TAG, "total_len %d", total_len);
  ESP_LOGI(TAG, "base_path %s",
           ((rest_server_context_t *)(req->user_ctx))->base_path);

  cJSON *root = cJSON_Parse(buf);

  if (root == NULL)
    return ESP_FAIL;

  cJSON *ssid = cJSON_GetObjectItem(root, SSID_KEY);
  cJSON *pass = cJSON_GetObjectItem(root, PASS_KEY);
  cJSON *broker = cJSON_GetObjectItem(root, BROKER_KEY);

  if ((ssid == NULL) || (broker == NULL)) {
    char resp[250] = {0};

    cJSON_Delete(root);
    sprintf(resp, "Post control value wrong");

    if (ssid == NULL)
      strcat(resp, " no ssid");

    if (broker == NULL)
      strcat(resp, " no broker");

    httpd_resp_sendstr(req, resp);
    return ESP_FAIL;
  }

  char *gotJson = cJSON_Print(root);

  if (gotJson != NULL) {
    ESP_LOGI(TAG, "Got json");
    ESP_LOGI(TAG, "%s", gotJson);
    free(gotJson);
  }

  char uuid[38] = {0};

  if (sh_take_semphr(shSys->sys.semphr)) {
    strcpy(shSys->comm.ssid, ssid->valuestring);
    strcpy(shSys->comm.pass, pass->valuestring);
    strcpy(shSys->comm.broker, broker->valuestring);
    shSys->sys.save = true;
    strcpy(uuid, shSys->device.uuid);
    xSemaphoreGive(shSys->sys.semphr);
  }

  cJSON_Delete(root);
  httpd_resp_set_type(req, "application/json");

  cJSON *retJson = cJSON_CreateObject();
  cJSON *dev = cJSON_CreateObject();

  cJSON_AddStringToObject(dev, UUID_KEY, uuid);
  cJSON_AddItemToObject(retJson, "Device", dev);
  const char *resp = cJSON_Print(retJson);
  cJSON_Delete(retJson);
  httpd_resp_sendstr(req, resp);
  free((void *)resp);

  xEventGroupSetBits(shSys->sys.events, SH_SAVE_BIT);

  return ESP_OK;
}

esp_err_t sh_start_rest_server(const char *base_path) {
  esp_err_t ret = ESP_OK;

  ESP_RETURN_ON_FALSE(base_path && strlen(base_path) < ESP_VFS_PATH_MAX,
                      ESP_ERR_INVALID_ARG, TAG, "Invalid base path");
  rest_server_context_t *rest_context =
      calloc(1, sizeof(rest_server_context_t));
  ESP_RETURN_ON_FALSE(rest_context, ESP_ERR_NO_MEM, TAG,
                      "No memory for rest context");
  strlcpy(rest_context->base_path, base_path, sizeof(rest_context->base_path));

  httpd_handle_t server = NULL;
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.uri_match_fn = httpd_uri_match_wildcard;

  ESP_LOGI(TAG, "Starting HTTP Server");
  ESP_GOTO_ON_ERROR(httpd_start(&server, &config), err, TAG,
                    "Failed to start http server");

  httpd_uri_t system_info_get_uri = {.uri = "/api/v1/system/info",
                                     .method = HTTP_GET,
                                     .handler = sh_system_info_get_handler,
                                     .user_ctx = rest_context};
  httpd_register_uri_handler(server, &system_info_get_uri);

  httpd_uri_t config_post_uri = {.uri = "/api/v1/system/config",
                                 .method = HTTP_POST,
                                 .handler = sh_config_post_handler,
                                 .user_ctx = rest_context};
  httpd_register_uri_handler(server, &config_post_uri);

  return ESP_OK;
err:
  if (rest_context) {
    free(rest_context);
  }
  return ret;
}

void sh_comm_init(void *pvParameters) {
  int wifiType = -1;

  shSys = (shsys_t *)pvParameters;

  ESP_ERROR_CHECK(esp_netif_init());
  ESP_ERROR_CHECK(esp_event_loop_create_default());
  sh_initialise_mdns();
  netbiosns_init();
  netbiosns_set_name(MDNS_HOST_NAME);

  if (sh_take_semphr(shSys->sys.semphr)) {
    wifiType = shSys->comm.wifiType;
    xSemaphoreGive(shSys->sys.semphr);
  }

  if (wifiType == sh_sta_mode)
    netif = esp_netif_create_default_wifi_sta();
  else
    netif = esp_netif_create_default_wifi_ap();

  configASSERT(netif != NULL);

  ESP_ERROR_CHECK(sh_start_rest_server("/www"));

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

  if (wifiType == sh_sta_mode) {
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
  } else {
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
  }

  wifi_config_t wifi_config = {0};

  if (wifiType == sh_sta_mode) {
    wifi_config.sta.threshold.authmode = WIFI_AUTH_WPA_WPA2_PSK;

    if (sh_take_semphr(shSys->sys.semphr)) {
      strcpy((char *)wifi_config.sta.ssid, shSys->comm.ssid);
      strcpy((char *)wifi_config.sta.password, shSys->comm.pass);
      xSemaphoreGive(shSys->sys.semphr);
    }

    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));
  } else {
    strcpy((char *)wifi_config.ap.ssid, WIFI_SSID);
    wifi_config.ap.ssid_len = strlen(WIFI_SSID);
    wifi_config.ap.channel = 1;
    wifi_config.ap.max_connection = 10;
    wifi_config.ap.authmode = WIFI_AUTH_OPEN;
    wifi_config.ap.pmf_cfg = (wifi_pmf_config_t){
        .required = false,
    };

    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &wifi_config));
  }

  ESP_ERROR_CHECK(esp_wifi_start());

  ESP_LOGI(TAG, "Init...");
}