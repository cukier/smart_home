#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "esp_sntp.h"

#include "smart_home_sys.h"

static const char *TAG = "ktime";

static SemaphoreHandle_t semphr;
static int needGetTime = false;
static shsys_t *shsys = NULL;

#define INET6_ADDRSTRLEN 48

static void getTime(char *buff, size_t size, char *fmt) {
  time_t now = 0;
  struct tm timeinfo = {0};

  time(&now);
  localtime_r(&now, &timeinfo);
  strftime(buff, size, fmt, &timeinfo);
}

static void time_sync_notification_cb(struct timeval *tv) {
  char strtime[64];

  ESP_LOGI(TAG, "Notification of a time synchronization event");

  if (needGetTime) {
    needGetTime = 0;
    xEventGroupSetBits(shsys->sys.events, SH_TIME_ON);
    getTime(strtime, 64, "%c");
    ESP_LOGI(TAG, "%s", strtime);
  }
}

static void print_servers(void) {
  ESP_LOGI(TAG, "List of configured NTP servers:");

  for (uint8_t i = 0; i < SNTP_MAX_SERVERS; ++i) {
    if (esp_sntp_getservername(i)) {
      ESP_LOGI(TAG, "server %d: %s", i, esp_sntp_getservername(i));
    } else {
      // we have either IPv4 or IPv6 address, let's print it
      char buff[48];
      ip_addr_t const *ip = esp_sntp_getserver(i);

      if (ipaddr_ntoa_r(ip, buff, 48) != NULL)
        ESP_LOGI(TAG, "server %d: %s", i, buff);
    }
  }
}

void sh_time_init(void *pvParameters) {
  shsys = (shsys_t *)pvParameters;

  semphr = xSemaphoreCreateMutex();
  configASSERT(semphr != NULL);
  xSemaphoreGive(semphr);

  needGetTime = 1;

  esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG(
      "ntp.netnod.se"); // pool.ntp.org //ntp.netnod.se
  config.smooth_sync = true;
  config.sync_cb = time_sync_notification_cb;

  esp_netif_sntp_init(&config);

  print_servers();

  while (esp_netif_sntp_sync_wait(2000 / portTICK_PERIOD_MS) ==
         ESP_ERR_TIMEOUT) {
    ESP_LOGI(TAG, "Waiting for system time to be set...");
  }

  setenv("TZ", "UTC+3", 1);
  tzset();
}

void sh_time_deinit() { esp_netif_sntp_deinit(); }

uint64_t sh_time_getTs() {
  if (sh_take_semphr(semphr)) {
    char tsStr[12] = {0};

    getTime(tsStr, 12, "%s");
    xSemaphoreGive(semphr);

    return (uint64_t)atoll(tsStr);
  }

  return -1;
}