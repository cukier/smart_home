#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "comm.h"
#include "smart_home_sys.h"
#include "shmqtt.h"

#include "nvs_flash.h"

#include "esp_log.h"

void app_main(void) {
  const char *TAG = "smart_home";

  ESP_ERROR_CHECK(nvs_flash_init());

  shsys_t *shsys = (shsys_t *)calloc(1, sizeof(shsys_t));
  configASSERT(shsys != NULL);
  shsys->events = xEventGroupCreate();
  configASSERT(shsys->events != NULL);

  k_comm_init(shsys);

  for (;;) {
    EventBits_t bits = xEventGroupWaitBits(shsys->events, SH_ALL_BITS, pdTRUE,
                                           pdFALSE, pdMS_TO_TICKS(1000));

    if (bits & SH_WIFI_ON) {
      ESP_LOGI(TAG, "Wifi conectado");
      sh_mqtt_task(shsys);
    } else if (bits & SH_WIFI_OFF) {
      ESP_LOGI(TAG, "Wifi desconectado");
    }

    taskYIELD();
  }

  vTaskDelete(NULL);
}
