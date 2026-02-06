#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "comm.h"
#include "shinput.h"
#include "shmqtt.h"
#include "shtime.h"
#include "smart_home_sys.h"

#include "nvs_flash.h"

#include "esp_log.h"

#include <string.h>

static shsys_t *shsSysInit() {
  shsys_t *shsys = (shsys_t *)calloc(1, sizeof(shsys_t));
  configASSERT(shsys != NULL);

  shsys->sys.events = xEventGroupCreate();
  configASSERT(shsys->sys.events != NULL);

  shsys->device.cliente = (char *)calloc(512, sizeof(char));
  configASSERT(shsys->device.cliente != NULL);
  strcpy(shsys->device.cliente, CONFIG_CLIENTE);
  shsys->device.funcao = (char *)calloc(512, sizeof(char));
  configASSERT(shsys->device.funcao != NULL);
  strcpy(shsys->device.funcao, CONFIG_FUNCAO);
  shsys->device.local = (char *)calloc(512, sizeof(char));
  configASSERT(shsys->device.local != NULL);
  strcpy(shsys->device.local, CONFIG_LOCAL);

  return shsys;
}

void app_main(void) {
  TaskHandle_t InputTaskHandle = NULL;

  const char *TAG = "smart_home";
  shsys_t *shsys = shsSysInit();

  ESP_ERROR_CHECK(nvs_flash_init());

  k_comm_init(shsys);

  xTaskCreatePinnedToCore(sh_input_task, "sh_input_task", 4096, (void *)shsys,
                          5, &InputTaskHandle, 0);

  for (;;) {
    EventBits_t bits = xEventGroupWaitBits(
        shsys->sys.events, ALL_WIFI_BITS, pdTRUE, pdFALSE, pdMS_TO_TICKS(1000));

    if (bits & SH_WIFI_ON) {
      ESP_LOGI(TAG, "Wifi conectado");
      sh_time_init(shsys);
    } else if (bits & SH_TIME_ON) {
      ESP_LOGI(TAG, "Data atualizada");
      sh_mqtt_init(shsys);
    } else if (bits & SH_WIFI_OFF) {
      ESP_LOGI(TAG, "Wifi desconectado");
      sh_time_deinit();
    }

    taskYIELD();
  }

  vTaskDelete(NULL);
}
