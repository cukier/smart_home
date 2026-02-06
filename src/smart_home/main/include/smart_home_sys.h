#ifndef _INCLUDE_SHSYS_H
#define _INCLUDE_SHSYS_H

#include "freertos/event_groups.h"

#define SH_WIFI_OFF BIT0
#define SH_WIFI_ON BIT1
#define SH_ALL_BITS (SH_WIFI_OFF | SH_WIFI_ON)

typedef struct smartHomeStr {
  EventGroupHandle_t events;
} shsys_t;

#endif