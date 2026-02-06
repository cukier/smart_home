#ifndef MAIN_INCLUDE_SHTIME_H_
#define MAIN_INCLUDE_SHTIME_H_

#include <stdint.h>

void sh_time_init(void *pvParameters);
void sh_time_deinit();
uint64_t sh_time_getTs();

#endif //MAIN_INCLUDE_KTIME_H_