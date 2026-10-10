/*
 * lcd.h
 *
 *  Created on: 2024年7月9日
 *      Author: 23714
 */

#ifndef COMPONENTS_LONLYLIB_INCLUDE_BSP_H_
#define COMPONENTS_LONLYLIB_INCLUDE_BSP_H_

#include "driver/spi_master.h"
#include "driver/gpio.h"
#include "esp_lcd_st7735.h"
#include "iot_button.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif
/* LCD Dimensions */
#define LCD_H_RES          (160)    // LCD horizontal resolution,正对屏幕，左右像素
#define LCD_V_RES          (80)    // LCD vertical resolution,正对屏幕，上下像素

/* LCD SPI Configuration */
#define LCD_SPI_NUM        (SPI2_HOST)       // SPI host to use
#define LCD_PIXEL_CLK_HZ   (40 * 1000 * 1000) // SPI clock frequency (40MHz)
#define LCD_CMD_BITS       (8)                // Command bit width
#define LCD_PARAM_BITS     (8)                // Parameter bit width
#define LCD_BITS_PER_PIXEL (16)               // Pixel bit width (RGB565 format)
#define LCD_BL_ON_LEVEL    (1)                // Backlight on level (1=high level, 0=low level)

/* LCD Pin Definitions */
#define LCD_GPIO_SCLK      (GPIO_NUM_1) // SPI clock pin
#define LCD_GPIO_MOSI      (GPIO_NUM_0) // SPI data output pin (ST7735 simplex, MISO not required)
#define LCD_GPIO_RST       (GPIO_NUM_NC) // Reset pin,没有该引脚
#define LCD_GPIO_DC        (GPIO_NUM_5) // Command/data distinction pin
#define LCD_GPIO_CS        (GPIO_NUM_3) // Chip select pin
#define LCD_GPIO_BL        (GPIO_NUM_4) // Backlight pin

extern lv_display_t *lvgl_disp;
extern lv_indev_t *disp_indev;   /* Input device (buttons) */
extern esp_lcd_panel_io_handle_t lcd_io;
extern esp_lcd_panel_handle_t lcd_panel;
/* LCD settings */

#define LCD_DRAW_BUFF_DOUBLE (1)
#define LCD_DRAW_BUFF_HEIGHT (20)
#define LCD_BL_ON_LEVEL     (1)

void bsp_init(void);
void idle();
/** \addtogroup g05_buttons
 *  @brief BSP Buttons
 *  @{
 */
typedef enum {
    BSP_BUTTON_CONFIG,
    BSP_BUTTON_NUM
} bsp_button_t;

#ifdef __cplusplus
}
#endif

#endif /* COMPONENTS_LONLYLIB_INCLUDE_LCD_H_ */


