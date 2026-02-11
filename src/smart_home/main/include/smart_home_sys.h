#ifndef _INCLUDE_SHSYS_H
#define _INCLUDE_SHSYS_H

#include "freertos/event_groups.h"

#define SH_WIFI_OFF BIT0
#define SH_WIFI_ON BIT1
#define SH_TIME_ON BIT2
#define ALL_WIFI_BITS (SH_WIFI_OFF | SH_WIFI_ON | SH_TIME_ON)

#define SH_I0 (BIT6)
#define SH_I1 (BIT7)
#define SH_I2 (BIT8)
#define SH_I3 (BIT9)
#define ALL_INPUTS_BITS (SH_I0 | SH_I1 | SH_I2 | SH_I3)

#define SH_ALL_BITS (ALL_WIFI_BITS | ALL_INPUTS_BITS)

#define sh_take_semphr(X) (xSemaphoreTake(X, portMAX_DELAY) == pdTRUE)

#define CLIENTE_KEY "cliente"
#define LOCAL_KEY "local"
#define FUNCAO_KEY "funcao"
#define DEVICE_KEY "Device"
#define SSID_KEY "ssid"
#define PASS_KEY "pass"
#define BRKER_KEY "broker"
#define CONN_KEY "Communication"

typedef struct smartHomeStr {
  struct deviceSTR {
    char *cliente;
    char *local;
    char *funcao;
  } device;

  struct sysSTR {
    EventGroupHandle_t events;
  } sys;

  struct connSTR {
    char *ssid;
    char *pass;
    char *broker;
  } comm;
} shsys_t;

#endif