#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "cJSON.h"
#include "lwip/apps/netbiosns.h"
#include "mdns.h"

#include "esp_check.h"
#include "esp_chip_info.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_vfs.h"
#include "esp_wifi.h"

#include "include/smart_home_sys.h"

#define WIFI_SSID "Smart Home"
#define MDNS_INSTANCE "smart home web server"
#define MDNS_HOST_NAME "smarthome"

#define SCRATCH_BUFSIZE (10240)

typedef struct rest_server_context {
  char base_path[ESP_VFS_PATH_MAX + 1];
  char scratch[SCRATCH_BUFSIZE];
} rest_server_context_t;

static const char *TAG = "softap_sta";

static shsys_t *shSys = NULL;

static void shWifiEventHandler(void *arg, esp_event_base_t event_base,
                               int32_t event_id, void *event_data) {
  if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
    esp_wifi_connect();
  } else if (event_base == WIFI_EVENT &&
             event_id == WIFI_EVENT_STA_DISCONNECTED) {
    esp_wifi_connect();
  } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
    ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
    ESP_LOGI(TAG, "got ip:" IPSTR, IP2STR(&event->ip_info.ip));
  }
}

static void shInitMdns(void) {
  mdns_init();
  mdns_hostname_set(MDNS_HOST_NAME);
  mdns_instance_name_set(MDNS_INSTANCE);

  mdns_txt_item_t serviceTxtData[] = {{"chip", CONFIG_IDF_TARGET},
                                      {"path", "/"}};

  ESP_ERROR_CHECK(
      mdns_service_add("ESP32-WebServer", "_http", "_tcp", 80, serviceTxtData,
                       sizeof(serviceTxtData) / sizeof(serviceTxtData[0])));
}

static esp_err_t shSystemInfoGetHandler(httpd_req_t *req) {
  esp_chip_info_t chip_info;
  cJSON *root = cJSON_CreateObject();

  httpd_resp_set_type(req, "application/json");

  esp_chip_info(&chip_info);
  cJSON_AddStringToObject(root, "chip", CONFIG_IDF_TARGET);
  cJSON_AddStringToObject(root, "idf_version", IDF_VER);
  cJSON_AddNumberToObject(root, "cores", chip_info.cores);
  cJSON_AddNumberToObject(root, "app version", CONFIG_BOOTLOADER_PROJECT_VER);

  const char *sys_info = cJSON_Print(root);

  httpd_resp_sendstr(req, sys_info);
  free((void *)sys_info);
  cJSON_Delete(root);

  return ESP_OK;
}

static esp_err_t shConfigPostHandler(httpd_req_t *req) {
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
  cJSON *broker = cJSON_GetObjectItem(root, BRKER_KEY);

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
    ESP_LOGI(TAG, "\n%s", gotJson);
    free(gotJson);
  }

  if (shTakeSemphr(shSys->sys.semphr)) {
    strcpy(shSys->comm.ssid, ssid->valuestring);
    strcpy(shSys->comm.pass, pass->valuestring);
    strcpy(shSys->comm.broker, broker->valuestring);
    xSemaphoreGive(shSys->sys.semphr);
  }

  cJSON_Delete(root);
  httpd_resp_set_type(req, "application/json");

  const char *resp = "{\"message\":\"Resource created successfully\"}";
  httpd_resp_send(req, resp, strlen(resp));

  xEventGroupSetBits(shSys->sys.events, SH_SAVE_BIT);

  return ESP_OK;
}

static esp_err_t shStartRestServer(const char *base_path) {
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
                                     .handler = shSystemInfoGetHandler,
                                     .user_ctx = rest_context};
  httpd_register_uri_handler(server, &system_info_get_uri);

  httpd_uri_t config_post_uri = {.uri = "/api/v1/system/config",
                                 .method = HTTP_POST,
                                 .handler = shConfigPostHandler,
                                 .user_ctx = rest_context};
  httpd_register_uri_handler(server, &config_post_uri);

  return ESP_OK;
err:
  if (rest_context) {
    free(rest_context);
  }
  return ret;
}

static void shInitWifi() {
  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  ESP_ERROR_CHECK(esp_wifi_init(&cfg));

  esp_event_handler_instance_t instance_any_id;
  esp_event_handler_instance_t instance_got_ip;
  ESP_ERROR_CHECK(esp_event_handler_instance_register(
      WIFI_EVENT, ESP_EVENT_ANY_ID, &shWifiEventHandler, NULL,
      &instance_any_id));
  ESP_ERROR_CHECK(esp_event_handler_instance_register(
      IP_EVENT, IP_EVENT_STA_GOT_IP, &shWifiEventHandler, NULL,
      &instance_got_ip));

  ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));

  wifi_config_t wifi_config = {
      .ap =
          {
              .ssid = WIFI_SSID,
              .ssid_len = strlen(WIFI_SSID),
              .channel = 1,
              .password = "",
              .max_connection = 10,
              .authmode = WIFI_AUTH_OPEN,
              .pmf_cfg =
                  {
                      .required = false,
                  },
          },
  };
  ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &wifi_config));
}

void shSoftStaTask(void *pvParameters) {
  shSys = (shsys_t *)pvParameters;

  ESP_ERROR_CHECK(esp_netif_init());
  ESP_ERROR_CHECK(esp_event_loop_create_default());

  shInitMdns();
  netbiosns_init();
  netbiosns_set_name(MDNS_HOST_NAME);
  esp_netif_create_default_wifi_ap();
  shInitWifi();

  ESP_ERROR_CHECK(esp_wifi_start());
  ESP_ERROR_CHECK(shStartRestServer("/www"));

  ESP_LOGI(TAG, "Init...");
}