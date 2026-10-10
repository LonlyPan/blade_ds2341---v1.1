/*
 * SPDX-FileCopyrightText: 2010-2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: CC0-1.0
 */

#include <stdio.h>
#include <inttypes.h>
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_system.h"

extern "C" {
#include "bsp.h"
#include "ds2431.h"
}

#include "ui.h"
#include "screens.h" // pick group declarations from here
#include "esp_lvgl_port.h"


// LCD horizontal resolution
extern "C"  void app_main(void)
{
/***********************LCD TEST ********************* */
    // printf("Hello world!\n");

    // lcd_test();

/***********************LVGL TEST ********************* */
    // printf("lvgl start!\n");
	// lcd_lvgl_init();
	// printf("lvgl end!\n");

    // while(1){
    //     printf("lvgl start!\n");
    //     vTaskDelay(pdMS_TO_TICKS(1000));
    // }
/***********************eez TEST ********************* */
    bsp_init();

    // call this before "ui_init()"
    ui_create_groups();
    // set group for your input device
    lv_indev_set_group(disp_indev, groups.group1);

    lvgl_port_lock(0);
	ui_init();
    lvgl_port_unlock();

    ds2431_init();
    while(1){

        lvgl_port_lock(0);
	    ui_tick();
        idle();
	    lvgl_port_unlock();
        vTaskDelay(pdMS_TO_TICKS(1));
    }
}