#ifndef _MAIN_INCLUDE_SHSYS_H
#define _MAIN_INCLUDE_SHSYS_H

#include "freertos/event_groups.h"
#include "freertos/semphr.h"

#define SH_I0 (BIT0)
#define SH_I1 (BIT1)
#define SH_I2 (BIT2)
#define SH_I3 (BIT3)
#define ALL_INPUTS_BITS (SH_I0 | SH_I1 | SH_I2 | SH_I3)

#define SH_WIFI_ON (BIT4)
#define SH_WIFI_OFF (BIT5)
#define SH_MQTT_ON (BIT6)
#define SH_MQTT_OFF (BIT7)
#define SH_TIME_ON (BIT8)
#define SH_TIME_OFF (BIT9)
#define ALL_WIFI_BITS (SH_WIFI_OFF | SH_WIFI_ON | SH_TIME_ON)

#define SH_SAVE_BIT (BIT10)

#define SH_ALL_BITS (ALL_WIFI_BITS | ALL_INPUTS_BITS | SH_SAVE_BIT)

#define sh_take_semphr(X) (xSemaphoreTake(X, portMAX_DELAY) == pdTRUE)

#define UUID_KEY "uuid"
#define DEVICE_KEY "Device"
#define SSID_KEY "ssid"
#define PASS_KEY "pass"
#define BROKER_KEY "broker"
#define IP_KEY "ip"
#define COMM_KEY "Communication"

#define shTakeSemphr(X) (xSemaphoreTake(X, portMAX_DELAY) == pdTRUE)

typedef struct smartHomeStr {
  struct deviceSTR {
    const char *uuid;
  } device;

  struct sysSTR {
    EventGroupHandle_t events;
    SemaphoreHandle_t semphr;
    bool save;
    bool mqtt;
    bool time;
  } sys;

  struct connSTR {
    char *ssid;
    char *pass;
    char *broker;
    char *ip;
    enum wifyConnType { sh_sta_mode, sh_ap_mode } wifiType;
  } comm;
} shsys_t;

#endif