
/***************************************************LCD *********************************** */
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
#include "esp_err.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_lcd_panel_ops.h"
#include "esp_check.h"
#include "esp_log.h"
#include "string.h"
#include "esp_lvgl_port.h"
#include "lv_demos.h"
#include "bsp.h"
#include "ds2431.h"
#include "ui.h"
#include "screens.h"

static const char *TAG = "LCD_DRIVER";       
esp_lcd_panel_io_handle_t lcd_io = NULL;  // LCD panel IO handle (SPI communication layer)
esp_lcd_panel_handle_t lcd_panel = NULL;  // LCD panel handle (ST7735 driver layer)
/* LVGL display and button */
lv_display_t *lvgl_disp = NULL;

static st7735_lcd_init_cmd_t st7735_init_cmds[] = {
    // Rcmd1                                                                                      // Software reset, 150 ms delay
    {ST7735_SLPOUT, (uint8_t[]){0x00}, 1, 120},                                                                                           // Out of sleep mode, 255 ms delay
    {ST7735_FRMCTR1, (uint8_t[]){0x05, 0x3C, 0x3C}, 3, 0},                                                                                // Frame rate ctrl - normal mode
    {ST7735_FRMCTR2, (uint8_t[]){0x05, 0x3C, 0x3C}, 3, 0},                                                                                // Frame rate control - idle mode
    {ST7735_FRMCTR3, (uint8_t[]){0x05, 0x3C, 0x3C, 0x05, 0x3C, 0x3C}, 6, 0},                                                              // Frame rate ctrl - partial mode
    {ST7735_INVCTR, (uint8_t[]){0x03}, 1, 0},                                                                                             // Display inversion ctrl
    {ST7735_PWCTR1, (uint8_t[]){0xA4, 0x04, 0x84}, 3, 0},                                                                                 // Power control
    {ST7735_PWCTR2, (uint8_t[]){0xC8}, 1, 0},                                                                                             // Power control
    {ST7735_PWCTR3, (uint8_t[]){0x0D, 0x00}, 2, 0},                                                                                       // Power control
    {ST7735_PWCTR4, (uint8_t[]){0x8D, 0x2A}, 2, 0},                                                                                       // Power control
    {ST7735_PWCTR5, (uint8_t[]){0x8D, 0xEE}, 2, 0},                                                                                       // Power control
    {ST7735_VMCTR1, (uint8_t[]){0x1D}, 1, 0},                                                                                             // Power control                                
    {ST7735_GMCTRP1, (uint8_t[]){0x0C, 0x0A, 0x06, 0x00, 0x1A, 0x11, 0x0B, 0x0A, 0x0B, 0x0C, 0x19, 0x33, 0x00, 0x06, 0x02, 0x10}, 16, 0}, // Positive Gamma
    {ST7735_GMCTRN1, (uint8_t[]){0x0D, 0x0F, 0x03, 0x00, 0x11, 0x0A, 0x06, 0x08, 0x09, 0x0D, 0x1C, 0x3A, 0x00, 0x09, 0x07, 0x10}, 16, 0}, // Negative Gamma
    {ST7735_TEON, (uint8_t[]){0x00}, 1, 0},
    {ST7735_COLMOD, (uint8_t[]){0x05}, 1, 0}, 
    {ST7735_MADCTL, (uint8_t[]){0xC8}, 1, 0},                                                                                 // Normal display on, no args, w/delay 10 ms delay

};


void lcd_fill_screen(esp_lcd_panel_handle_t panel_handle, uint16_t color)
{
    uint32_t pixel_count = LCD_H_RES * LCD_V_RES;
    uint8_t *color_buf = heap_caps_malloc(pixel_count * 2, MALLOC_CAP_DMA);
    if (color_buf == NULL) {
        ESP_LOGE("LCD", "malloc failed");
        return;
    }

    uint8_t color_high = (color >> 8) & 0xFF; 
    uint8_t color_low = color & 0xFF;         

    for (uint32_t i = 0; i < pixel_count; i++) {
        color_buf[i * 2]     = color_high;
        color_buf[i * 2 + 1] = color_low;
    }
    esp_lcd_panel_draw_bitmap(panel_handle, 0, 0,LCD_H_RES, LCD_V_RES, (uint16_t *)color_buf);
    free(color_buf);
}


static esp_err_t lcd_backlight_init(void)
{
    gpio_config_t bk_gpio_config = {
        .mode = GPIO_MODE_OUTPUT,
        .pin_bit_mask = 1ULL << LCD_GPIO_BL
    };
    return gpio_config(&bk_gpio_config);
}


static esp_err_t lcd_spi_bus_init(void)
{
    const spi_bus_config_t buscfg = {
        .sclk_io_num = LCD_GPIO_SCLK,
        .mosi_io_num = LCD_GPIO_MOSI,
        .miso_io_num = GPIO_NUM_NC,  // ST7735 doesn't need MISO (simplex communication)
        .quadwp_io_num = GPIO_NUM_NC,
        .quadhd_io_num = GPIO_NUM_NC,
        .max_transfer_sz = LCD_H_RES * LCD_V_RES * sizeof(uint16_t) 
    };
    return spi_bus_initialize(LCD_SPI_NUM, &buscfg, SPI_DMA_CH_AUTO);
}


esp_err_t lcd_init(void)
{
    esp_err_t ret = ESP_OK;
    // 1. Initialize backlight pin
    ESP_GOTO_ON_ERROR(lcd_backlight_init(), err, TAG, "Backlight init failed");

    // 2. Initialize SPI bus
    ESP_LOGD(TAG, "Initialize SPI bus for ST7735");
    ESP_GOTO_ON_ERROR(lcd_spi_bus_init(), err, TAG, "SPI bus init failed");

    // 3. Install LCD panel IO (SPI protocol adaptation)
    ESP_LOGD(TAG, "Install LCD panel IO (SPI)");
    const esp_lcd_panel_io_spi_config_t io_config = {
        .dc_gpio_num = LCD_GPIO_DC,
        .cs_gpio_num = LCD_GPIO_CS,
        .pclk_hz = LCD_PIXEL_CLK_HZ,
        .lcd_cmd_bits = LCD_CMD_BITS,
        .lcd_param_bits = LCD_PARAM_BITS,
        .spi_mode = 0,
        .trans_queue_depth = 10
    };
    ESP_GOTO_ON_ERROR(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)LCD_SPI_NUM, &io_config, &lcd_io), 
                      err, TAG, "Panel IO init failed");

    // st7735_vendor_config_t vendor_config={  
    // .init_cmds = st7735_init_cmds,
    // .init_cmds_size = sizeof(st7735_init_cmds) / sizeof(st7735_lcd_init_cmd_t),
    // };

    // 4. Install ST7735 LCD driver
    ESP_LOGD(TAG, "Install ST7735 panel driver");
    const esp_lcd_panel_dev_config_t panel_config = {
        .reset_gpio_num = LCD_GPIO_RST,
        .color_space = COLOR_RGB_ELEMENT_ORDER_BGR,
        .bits_per_pixel = LCD_BITS_PER_PIXEL,
        // .vendor_config =&vendor_config,
    };
    ESP_GOTO_ON_ERROR(esp_lcd_new_panel_st7735(lcd_io, &panel_config, &lcd_panel), 
                      err, TAG, "ST7735 driver init failed");

    // 5. Reset and initialize ST7735 panel
    ESP_LOGD(TAG, "Reset and init ST7735 panel");
    ESP_GOTO_ON_ERROR(esp_lcd_panel_reset(lcd_panel), err, TAG, "Panel reset failed");
    ESP_GOTO_ON_ERROR(esp_lcd_panel_init(lcd_panel), err, TAG, "Panel init failed");
    // 设置XY坐标偏移
    //ESP_GOTO_ON_ERROR(esp_lcd_panel_set_gap(lcd_panel,24,0),err, TAG, "Set gap failed");  // 竖屏
    ESP_GOTO_ON_ERROR(esp_lcd_panel_set_gap(lcd_panel,0,24),err, TAG, "Set gap failed");    // 横屏
    // 颜色反转关闭，ST7735默认是反转的
    ESP_GOTO_ON_ERROR(esp_lcd_panel_invert_color(lcd_panel, false), err, TAG, "Invert color failed");
    // Turn on LCD display
    ESP_GOTO_ON_ERROR(esp_lcd_panel_disp_on_off(lcd_panel, true), err, TAG, "Turn on display failed");
    lcd_fill_screen(lcd_panel, 0x0000);
    vTaskDelay(pdMS_TO_TICKS(500));

    // 6. Turn on LCD backlight
    vTaskDelay(pdMS_TO_TICKS(500));
    ESP_LOGD(TAG, "Turn on LCD backlight");
    ESP_GOTO_ON_ERROR(gpio_set_level(LCD_GPIO_BL, LCD_BL_ON_LEVEL), err, TAG, "Turn on backlight failed");

    ESP_LOGI(TAG, "ST7735 LCD init success");
    return ret;

err:
    // Initialization failed: Release allocated resources to avoid memory leak
    if (lcd_panel != NULL) {
        esp_lcd_panel_del(lcd_panel);
        lcd_panel = NULL;
    }
    if (lcd_io != NULL) {
        esp_lcd_panel_io_del(lcd_io);
        lcd_io = NULL;
    }
    spi_bus_free(LCD_SPI_NUM);
    ESP_LOGE(TAG, "ST7735 LCD init failed (err: %s)", esp_err_to_name(ret));
    return ret;
}

/************************* LVGL *************************************/
esp_err_t lcd_lvgl_lvgl_init(esp_lcd_panel_handle_t *ret_panel, esp_lcd_panel_io_handle_t *ret_io)
{
    /* Initialize LVGL */
    const lvgl_port_cfg_t lvgl_cfg = ESP_LVGL_PORT_INIT_CONFIG();
    ESP_RETURN_ON_ERROR(lvgl_port_init(&lvgl_cfg), TAG, "LVGL port initialization failed");


    /* Add LCD screen */
    ESP_LOGD(TAG, "Add LCD screen");
    const lvgl_port_display_cfg_t disp_cfg = {
        .io_handle = *ret_io,
        .panel_handle = *ret_panel,
        .buffer_size = LCD_H_RES * LCD_DRAW_BUFF_HEIGHT,
        .double_buffer = LCD_DRAW_BUFF_DOUBLE,
        .hres = LCD_H_RES,
        .vres = LCD_V_RES,
        .monochrome = false,
#if LVGL_VERSION_MAJOR >= 9
        .color_format = LV_COLOR_FORMAT_RGB565,
#endif
        .rotation = {
            .swap_xy = true,
            .mirror_x = false,
            .mirror_y = true,
        },
        .flags = {
            .buff_dma = true,
#if LVGL_VERSION_MAJOR >= 9
            .swap_bytes = true,
#endif
        }
    };
    lvgl_disp = lvgl_port_add_disp(&disp_cfg);
    return ESP_OK;
}



#define BSP_ERROR_CHECK_RETURN_ERR(x) do { \
        esp_err_t err_rc_ = (x);            \
        if (unlikely(err_rc_ != ESP_OK)) {  \
            return err_rc_;                 \
        }                                   \
    } while(0)


#define BSP_ERROR_CHECK_RETURN_NULL(x)  do { \
        if (unlikely((x) != ESP_OK)) {      \
            return NULL;                    \
        }                                   \
    } while(0)


/***********************BUTTON TEST ********************* */
#include "iot_button.h"
#include "esp_lvgl_port.h"
#include "esp_check.h"
#include "sdkconfig.h"
#include "driver/gpio.h"
#include "driver/i2c.h"
#include "lvgl.h"
#include "button_adc.h"
#include "button_gpio.h"
/* ADC Buttons */
typedef enum {
    BSP_ADC_BUTTON_PREV,
    BSP_ADC_BUTTON_ENTER,
    BSP_ADC_BUTTON_NEXT,
    BSP_ADC_BUTTON_NUM
} bsp_adc_button_t;

lv_indev_t *disp_indev = NULL;   /* Input device (buttons) */

static adc_oneshot_unit_handle_t bsp_adc_handle = NULL;

/**************************************************************************************************
 *
 * ADC interface
 *
 * There are multiple devices connected to ADC peripheral:
 *  - Buttons
 *
 * After initialization of ADC, use adc_handle when using ADC driver.
 **************************************************************************************************/

#define BSP_ADC_UNIT     ADC_UNIT_1

esp_err_t bsp_adc_initialize(void)
{
    /* ADC was initialized before */
    if (bsp_adc_handle != NULL) {
        return ESP_OK;
    }

    /* Initialize ADC */
    const adc_oneshot_unit_init_cfg_t init_config1 = {
        .unit_id = BSP_ADC_UNIT,
    };
    BSP_ERROR_CHECK_RETURN_ERR(adc_oneshot_new_unit(&init_config1, &bsp_adc_handle));

    return ESP_OK;
}

adc_oneshot_unit_handle_t bsp_adc_get_handle(void)
{
    return bsp_adc_handle;
}

// static const button_gpio_config_t bsp_button_config[1] = {
//     {
//         .active_level = false,
//         .gpio_num = GPIO_NUM_9,
//     },
// };

static const button_adc_config_t bsp_adc_button_config[3] = {
    {
        .adc_handle = &bsp_adc_handle,
        .unit_id = ADC_UNIT_1,
        .adc_channel = ADC_CHANNEL_2, // ADC1 channel 0 is GPIO1
        .button_index = BSP_ADC_BUTTON_PREV,
        .min = 720, // middle is 820mV
        .max = 920
    },
    {
        .adc_handle = &bsp_adc_handle,
        .unit_id = ADC_UNIT_1,
        .adc_channel = ADC_CHANNEL_2, // ADC1 channel 0 is GPIO1
        .button_index = BSP_ADC_BUTTON_ENTER,
        .min = 1550, // middle is 1650mV
        .max = 1750
    },
    {
        .adc_handle = &bsp_adc_handle,
        .unit_id = ADC_UNIT_1,
        .adc_channel = ADC_CHANNEL_2, // ADC1 channel 0 is GPIO1
        .button_index = BSP_ADC_BUTTON_NEXT,
        .min = 2170, // middle is 2270mV
        .max = 2370
    },
};

const button_config_t btn_adc_cfg = {0};
button_handle_t pre_btn_handle = NULL;
button_handle_t enter_btn_handle = NULL;        
button_handle_t next_btn_handle = NULL;


static lv_indev_t *bsp_display_indev_init(lv_display_t *disp)
{
    // /* Initialize ADC and get ADC handle */
    BSP_ERROR_CHECK_RETURN_NULL(bsp_adc_initialize());
    bsp_adc_handle = bsp_adc_get_handle();

    // 假设使用 button_create 创建句柄，需要根据实际API调整
    iot_button_new_adc_device(&btn_adc_cfg,&bsp_adc_button_config[BSP_ADC_BUTTON_PREV],&pre_btn_handle);
    iot_button_new_adc_device(&btn_adc_cfg,&bsp_adc_button_config[BSP_ADC_BUTTON_NEXT],&next_btn_handle);
    iot_button_new_adc_device(&btn_adc_cfg,&bsp_adc_button_config[BSP_ADC_BUTTON_ENTER],&enter_btn_handle);

    const lvgl_port_nav_btns_cfg_t btns = {
        .disp = disp,
        .button_prev = pre_btn_handle,
        .button_next = next_btn_handle,
        .button_enter = enter_btn_handle
    };

    return lvgl_port_add_navigation_buttons(&btns);
    //return 0;
}


lv_indev_t *bsp_display_get_input_dev(void)
{
    return disp_indev;
}

static uint8_t ds2431_current_id = 1;
static uint8_t ds2431_write_error_cnt = 0;
static volatile bool write_in_progress = false; // 标记写操作进行中，防止idle()覆盖状态显示

void ds2431_write_clear()
{
    ds2431_write_error_cnt = 0;
    ds2431_current_id = 1;
}
static void button_single_click_cb(void *arg,void *usr_data)
{

    char textArray[10];
    ESP_LOGI(TAG, "BUTTON_SINGLE_CLICK");
    int16_t current_screen = eez_flow_get_current_screen();
    if(current_screen == SCREEN_ID_WRITE_PAGE){
        write_in_progress = true; // 阻止idle()覆盖状态显示
        ESP_LOGE(TAG, "ds2431_write start");
        bool ret = ds2431_write(ds2431_current_id);
        if(ret){
            if(ds2431_current_id >= 50){
                ds2431_current_id = 1;
                lvgl_port_lock(100);
                lv_label_set_text(objects.write_page_status_label, "#00ff00 通过 #");
                lv_label_set_recolor(objects.write_page_status_label,true);
                lvgl_port_unlock();
                vTaskDelay(3000 / portTICK_PERIOD_MS);
            }else{
                ds2431_current_id++;
                lvgl_port_lock(100);
                lv_label_set_text(objects.write_page_status_label, "#00ff00 成功 #");
                lv_label_set_recolor(objects.write_page_status_label,true);
                lvgl_port_unlock();
            }

            vTaskDelay(1000 / portTICK_PERIOD_MS);

            sprintf(textArray, "%d", ds2431_current_id);
            lvgl_port_lock(100);
            lv_label_set_text(objects.write_page_id_label,textArray);
            lv_label_set_text(objects.write_page_status_label, "#ffff00 准备 #");
            lv_label_set_recolor(objects.write_page_status_label,true);
            lvgl_port_unlock();

            ESP_LOGI(TAG, "ds2431_write success");
        } else{
            ds2431_write_error_cnt++;
            ESP_LOGE(TAG, "ds2431_write failed");
            lvgl_port_lock(100);
            lv_label_set_text(objects.write_page_status_label, "#ff0000 失败 #");
            lv_label_set_recolor(objects.write_page_status_label,true);
            lvgl_port_unlock();

            vTaskDelay(2000 / portTICK_PERIOD_MS);

            sprintf(textArray, "%d", ds2431_current_id);
            lvgl_port_lock(100);
            lv_label_set_text(objects.write_page_id_label,textArray);
            lv_label_set_text(objects.write_page_status_label, "#ffff00 准备 #");
            lv_label_set_recolor(objects.write_page_status_label,true);
            lvgl_port_unlock();
        }
        write_in_progress = false;
    }else if(current_screen == SCREEN_ID_READ_PAGE){
        ESP_LOGE(TAG, "ds2431_read start");
        uint8_t read_id = ds2431_read();
        if( read_id >= 1 &&  read_id <= 50){
            sprintf(textArray, "%d", read_id);
            lvgl_port_lock(100);
            lv_label_set_text(objects.read_page_id_label,textArray);
            lv_label_set_text(objects.read_page_status_label, "#00ff00 成功 #");
            lv_label_set_recolor(objects.read_page_status_label,true);
            lvgl_port_unlock();

            vTaskDelay(1000 / portTICK_PERIOD_MS);

            lvgl_port_lock(100);
            lv_label_set_text(objects.read_page_status_label, "#ffff00 准备 #");
            lv_label_set_recolor(objects.read_page_status_label,true);
            lvgl_port_unlock();

            ESP_LOGI(TAG, "ds2431_read success");
        } else{
            ESP_LOGE(TAG, "ds2431_read failed");
            lvgl_port_lock(100);
            lv_label_set_text(objects.read_page_id_label,"0");
            lv_label_set_text(objects.read_page_status_label, "#ff0000 失败 #");
            lv_label_set_recolor(objects.read_page_status_label,true);
            lvgl_port_unlock();
        }
    }
}

// 编程界面下：左键减编号
static void button_prev_click_cb(void *arg, void *usr_data)
{
    int16_t current_screen = eez_flow_get_current_screen();
    if(current_screen == SCREEN_ID_WRITE_PAGE && !write_in_progress){
        if(ds2431_current_id > 1){
            ds2431_current_id--;
        }
        char textArray[10];
        sprintf(textArray, "%d", ds2431_current_id);
        lvgl_port_lock(100);
        lv_label_set_text(objects.write_page_id_label, textArray);
        lvgl_port_unlock();
    }
}

// 编程界面下：右键加编号
static void button_next_click_cb(void *arg, void *usr_data)
{
    int16_t current_screen = eez_flow_get_current_screen();
    if(current_screen == SCREEN_ID_WRITE_PAGE && !write_in_progress){
        if(ds2431_current_id < 50){
            ds2431_current_id++;
        }
        char textArray[10];
        sprintf(textArray, "%d", ds2431_current_id);
        lvgl_port_lock(100);
        lv_label_set_text(objects.write_page_id_label, textArray);
        lvgl_port_unlock();
    }
}


void idle()
{
    static int8_t last_screen = -1;
    char textArray[10];
    int16_t current_screen = eez_flow_get_current_screen();
    if(current_screen == SCREEN_ID_MAIN){
        ds2431_write_clear();
    }else if (current_screen == SCREEN_ID_WRITE_PAGE)
    {
        // 写操作进行中时不覆盖状态显示
        if (!write_in_progress) {
            sprintf(textArray, "%d", ds2431_current_id);
            lv_label_set_text(objects.write_page_id_label,textArray);
            lv_label_set_text(objects.write_page_status_label, "#ffff00 准备 #");
            lv_label_set_recolor(objects.write_page_status_label,true);
        }
    }
    last_screen = current_screen;
}
void button_init(){
    // create gpio button
    const button_config_t btn_cfg = {0};
    const button_gpio_config_t btn_gpio_cfg = {
        .gpio_num = GPIO_NUM_9,
        .active_level = 0,
    };
    button_handle_t gpio_btn = NULL;
    esp_err_t ret = iot_button_new_gpio_device(&btn_cfg, &btn_gpio_cfg, &gpio_btn);
    if(NULL == gpio_btn) {
        ESP_LOGE(TAG, "Button create failed");
    }

    iot_button_register_cb(gpio_btn, BUTTON_SINGLE_CLICK, NULL, button_single_click_cb,NULL);

    // 注册编程界面下左右按键回调：左键减编号、右键加编号
    if (pre_btn_handle) {
        iot_button_register_cb(pre_btn_handle, BUTTON_SINGLE_CLICK, NULL, button_prev_click_cb, NULL);
    }
    if (next_btn_handle) {
        iot_button_register_cb(next_btn_handle, BUTTON_SINGLE_CLICK, NULL, button_next_click_cb, NULL);
    }
}


void bsp_init()
{
	ESP_ERROR_CHECK(lcd_init());
	    /* Touch initialization */
	ESP_ERROR_CHECK(lcd_lvgl_lvgl_init(&lcd_panel, &lcd_io));	

    //lv_demo_music();

    disp_indev = bsp_display_indev_init(lvgl_disp);
    
    button_init();
    /* Task lock */
    //lvgl_port_lock(0);
    
    //lv_demo_music();      /* A widgets example */
    //lv_demo_stress();      /* A widgets example */
        /* Task unlock */
    //lvgl_port_unlock();
}
