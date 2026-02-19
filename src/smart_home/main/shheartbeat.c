#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "driver/gpio.h"
#include "driver/ledc.h"

#include "esp_log.h"

#include "math.h"

#include "include/smart_home_sys.h"

#define LEDC_TIMER LEDC_TIMER_0
#define LEDC_MODE LEDC_LOW_SPEED_MODE
#define LEDC_DUTY_RES LEDC_TIMER_13_BIT // 13-bit resolution (0-8191)
#define LEDC_FREQUENCY (5000)           // 5 kHz frequency

static const gpio_num_t PIN_RED = GPIO_NUM_13;
static const gpio_num_t PIN_GREEN = GPIO_NUM_14;
static const gpio_num_t PIN_BLUE = GPIO_NUM_15;
static const ledc_channel_t ledc_channel_red = LEDC_CHANNEL_0;
static const ledc_channel_t ledc_channel_green = LEDC_CHANNEL_1;
static const ledc_channel_t ledc_channel_blue = LEDC_CHANNEL_2;

static const char *TAG = "shheartbeat_task";

float getAmp(const uint16_t angle, const uint32_t amplitude) {
  return (sinf((float)(angle % 360) * 0.0174532925f) + 1.0f) *
         (amplitude / 2.0f);
}

void led_init(void) {
  ledc_timer_config_t ledc_timer = {.speed_mode = LEDC_MODE,
                                    .timer_num = LEDC_TIMER,
                                    .duty_resolution = LEDC_DUTY_RES,
                                    .freq_hz = LEDC_FREQUENCY,
                                    .clk_cfg = LEDC_AUTO_CLK};
  ESP_ERROR_CHECK(ledc_timer_config(&ledc_timer));

  ledc_channel_config_t led_ch[3] = {{.channel = ledc_channel_red,
                                      .gpio_num = PIN_RED,
                                      .timer_sel = LEDC_TIMER,
                                      .speed_mode = LEDC_MODE,
                                      .duty = 0,
                                      .hpoint = 0},
                                     {.channel = ledc_channel_green,
                                      .gpio_num = PIN_GREEN,
                                      .timer_sel = LEDC_TIMER,
                                      .speed_mode = LEDC_MODE,
                                      .duty = 0,
                                      .hpoint = 0},
                                     {.channel = ledc_channel_blue,
                                      .gpio_num = PIN_BLUE,
                                      .timer_sel = LEDC_TIMER,
                                      .speed_mode = LEDC_MODE,
                                      .duty = 0,
                                      .hpoint = 0}};

  for (int i = 0; i < 3; i++) {
    ESP_ERROR_CHECK(ledc_channel_config(&led_ch[i]));
  }

  ESP_ERROR_CHECK(ledc_fade_func_install(0));
}

void sh_heartbeat_task(void *pvParameters) {
  uint16_t angle = 0;
  const uint32_t MAX_DUTY = 8191; // 2^13 - 1
  const uint32_t STEP_MS = 100;   // Match your vTaskDelay

  led_init();
  ESP_LOGI(TAG, "Init...");

  for (;;) {
    uint32_t amp1 = (uint32_t)getAmp(angle, MAX_DUTY);
    uint32_t amp2 = (uint32_t)getAmp(angle + 120, MAX_DUTY);
    uint32_t amp3 = (uint32_t)getAmp(angle + 240, MAX_DUTY);

    ledc_set_fade_with_time(LEDC_LOW_SPEED_MODE, ledc_channel_red, amp1,
                            STEP_MS);
    ledc_fade_start(LEDC_LOW_SPEED_MODE, ledc_channel_red, LEDC_FADE_NO_WAIT);
    ledc_set_fade_with_time(LEDC_LOW_SPEED_MODE, ledc_channel_green, amp2,
                            STEP_MS);
    ledc_fade_start(LEDC_LOW_SPEED_MODE, ledc_channel_green, LEDC_FADE_NO_WAIT);
    ledc_set_fade_with_time(LEDC_LOW_SPEED_MODE, ledc_channel_blue, amp3,
                            STEP_MS);
    ledc_fade_start(LEDC_LOW_SPEED_MODE, ledc_channel_blue, LEDC_FADE_NO_WAIT);

    // Optional: Keep your debug print
    // printf("ang %d R %lu G %lu B %lu\n", angle, amp1, amp2, amp3);

    angle = (angle + 1) % 360;
    vTaskDelay(pdMS_TO_TICKS(STEP_MS));
  }
  vTaskDelete(NULL);
}
