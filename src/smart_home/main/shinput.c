#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "driver/gpio.h"

#include "esp_log.h"

#include "include/smart_home_sys.h"

void sh_input_task(void *pvParameters) {
  uint8_t lastInputs = -1;
  const char *TAG = "input";
  shsys_t *shsys = (shsys_t *)pvParameters;

  const gpio_num_t pin_rst = GPIO_NUM_0;
  const gpio_num_t pin_i0 = GPIO_NUM_18;
  const gpio_num_t pin_i1 = GPIO_NUM_19;
  const gpio_num_t pin_i2 = GPIO_NUM_21;
  const gpio_num_t pin_i3 = GPIO_NUM_22;

  ESP_ERROR_CHECK(gpio_reset_pin(pin_i0));
  ESP_ERROR_CHECK(gpio_reset_pin(pin_i1));
  ESP_ERROR_CHECK(gpio_reset_pin(pin_i2));
  ESP_ERROR_CHECK(gpio_reset_pin(pin_i3));
  ESP_ERROR_CHECK(gpio_reset_pin(pin_rst));

  gpio_config_t input_config = {
      .intr_type = GPIO_INTR_DISABLE,
      .mode = GPIO_MODE_INPUT,
      .pin_bit_mask = (1ULL << pin_i0 | (1ULL << pin_i1) | (1ULL << pin_i2) |
                       (1ULL << pin_i3) | (1ULL << pin_rst)),
      .pull_down_en = 0,
      .pull_up_en = 0};

  ESP_ERROR_CHECK(gpio_config(&input_config));
  ESP_LOGI(TAG, "Init...");

  for (;;) {
    uint8_t inputs = 0;

    vTaskDelay(10);

    inputs |= (!(gpio_get_level(pin_i0))) & BIT0;
    inputs |= ((!(gpio_get_level(pin_i1)) << 1) & BIT1);
    inputs |= ((!(gpio_get_level(pin_i2)) << 2) & BIT2);
    inputs |= ((!(gpio_get_level(pin_i3)) << 3) & BIT3);
    inputs &= 0x0F;

    if (lastInputs != inputs) {
      lastInputs = inputs;

      ((inputs & BIT0) != 0) ? xEventGroupSetBits(shsys->sys.events, SH_I0)
                             : xEventGroupClearBits(shsys->sys.events, SH_I0);
      ((inputs & BIT1) != 0) ? xEventGroupSetBits(shsys->sys.events, SH_I1)
                             : xEventGroupClearBits(shsys->sys.events, SH_I1);
      ((inputs & BIT2) != 0) ? xEventGroupSetBits(shsys->sys.events, SH_I2)
                             : xEventGroupClearBits(shsys->sys.events, SH_I2);
      ((inputs & BIT3) != 0) ? xEventGroupSetBits(shsys->sys.events, SH_I3)
                             : xEventGroupClearBits(shsys->sys.events, SH_I3);
    }

    taskYIELD();
  }

  vTaskDelete(NULL);
}