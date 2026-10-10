#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

void ds2431_init(void);
bool ds2431_check(void);
bool ds2431_write(uint8_t id);
uint8_t ds2431_read();