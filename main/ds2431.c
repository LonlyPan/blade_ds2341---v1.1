
/*
 * SPDX-FileCopyrightText: 2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Unlicense OR CC0-1.0
 */
#include "esp_log.h"
#include "esp_check.h"
#include "onewire_bus.h"
#include "onewire_device.h"
#include "driver/gpio.h"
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
#include "ds2431.h"
#include "onewire_bus_interface.h"



uint16_t ds2431_crc16(const uint8_t* input, uint16_t len, uint16_t crc)
{

    static const uint8_t oddparity[16] =
        { 0, 1, 1, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0, 1, 1, 0 };

    for (uint16_t i = 0 ; i < len ; i++) {
      // Even though we're just copying a byte from the input,
      // we'll be doing 16-bit computation with it.
      uint16_t cdata = input[i];
      cdata = (cdata ^ crc) & 0xff;
      crc >>= 8;

      if (oddparity[cdata & 0x0F] ^ oddparity[cdata >> 4])
          crc ^= 0xC001;

      cdata <<= 6;
      crc ^= cdata;
      cdata <<= 1;
      crc ^= cdata;
    }
    return crc;
}


bool ds2431_check_crc16(const uint8_t* input, uint16_t len, const uint8_t* inverted_crc, uint16_t crc)
{
    crc = ~ds2431_crc16(input, len, crc);
    return (crc & 0xFF) == inverted_crc[0] && (crc >> 8) == inverted_crc[1];
}

static const char *TAG = "test-app";

onewire_bus_handle_t bus;
uint8_t current_id = 1; 
uint8_t read_byte = 0; 

void ds2431_init(void)
{
    // install new 1-wire bus
    onewire_bus_config_t bus_config = {
        .bus_gpio_num = GPIO_NUM_6,
        .flags = {
            .en_pull_up = 1, // enable internal pull-up resistor
        }
    };
    onewire_bus_rmt_config_t rmt_config = {
        .max_rx_bytes = 8, // 1byte ROM command + 8byte ROM number + 1byte device command
    };
    ESP_ERROR_CHECK(onewire_new_bus_rmt(&bus_config, &rmt_config, &bus));
    ESP_LOGI(TAG, "1-Wire bus installed on GPIO%d", bus_config);
}
const static uint8_t DS2431_READ_RETRY = 2;     // 读验证失败后最多重试次数
const static uint8_t DS2431_CMD_SIZE = 3;       //  命令字节数
const static uint8_t DS2431_CRC_SIZE = 2;       //  CRC的字节数
const static uint8_t DS2431_ROW_SIZE = 8;       //  DS2431每行的字节数。8 字节对齐进行读写
const static uint16_t DS2431_BUFFER_SIZE = DS2431_ROW_SIZE + DS2431_CMD_SIZE + DS2431_CRC_SIZE;
const static uint8_t DS2431_PF_MASK = 0x07;     //  E/S（状态）字节的有效位掩码，表示写入是否成功以及是否需要再次验证

bool ds2431_check(){

    esp_err_t ret = bus->reset(bus);
    if(ret != ESP_OK){
        ESP_LOGE(TAG, "Failed to reset 1-Wire bus");
        return false;
    }  else{
        ESP_LOGI(TAG, "1-Wire bus reset successfully");
        return true;
    }
}


//  写id，必须先发送写暂存器命令和地址，然后发送数据，芯片会自动发回CRC，我们可以读回CRC进行验证暂存器里的数据是否正确
//  然后发送 0xAA 读取校验数据（地址和状态字节）
//  然后根据地址和状态字节判断是否需要再次读取暂存器数据进行验证，最多重试3次
bool ds2431_write(uint8_t id){

    uint8_t error_count = 0;
    bool verify = false; // 用于标记是否需要再次验证写入结果
    uint8_t buffer[DS2431_BUFFER_SIZE];
    uint8_t crc16[DS2431_CRC_SIZE];
    uint16_t CRC16_DATA = 0;

    uint16_t address = 0;  //  写入的内存地址，DS2431的EEPROM地址范围是0x0000-0x00FF，只写入第一行（0x0000-0x0007）

    uint8_t data[8] = {0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}; // example data to write
    data[0] = id; // 将ID写入数据的第一个字节

    // Prepare buffer data
    buffer[0] = 0x0F;   // 写暂存器命令
    buffer[1] = address&0xFF;
    buffer[2] = (address>>8)&0xFF;
    memcpy(&buffer[DS2431_CMD_SIZE], data, 8); // Copy data to buffer

    esp_err_t ret = bus->reset(bus);
    if(ret != ESP_OK){
        ESP_LOGE(TAG, "Failed to reset 1-Wire bus when starting write operation");
        return false;
    }
    ret = bus->write_bytes(bus, (uint8_t[]){0xCC}, 1); // Skip ROM
    if(ret != ESP_OK){ ESP_LOGE(TAG, "Skip ROM failed"); return false; }
    ret = bus->write_bytes(bus, buffer, DS2431_CMD_SIZE + 8); // 发送写暂存器命令及地址
    if(ret != ESP_OK){ ESP_LOGE(TAG, "Write scratchpad failed"); return false; }
    ret = bus->read_bytes(bus, crc16, DS2431_CRC_SIZE); // 读回crc
    if(ret != ESP_OK){ ESP_LOGE(TAG, "Read CRC failed"); return false; }
    CRC16_DATA = (crc16[1] << 8) | crc16[0];

    if (!ds2431_crc16(buffer, DS2431_CMD_SIZE + 8, CRC16_DATA)){
        verify = true; //CRC not matching, try to read again
        ESP_LOGE(TAG, "Failed to verify CRC");
    } else{
        ESP_LOGI(TAG, "CRC verified successfully");
    }
    // Read verification
    // Prepare buffer data
    buffer[0] = 0xAA;
    do {
        //Read scratchpad to compare with the data sent
        ret = bus->reset(bus);
        if(ret != ESP_OK){
            ESP_LOGE(TAG, "Failed to reset 1-Wire bus when Read verification");
             return false;
        }
        ret = bus->write_bytes(bus, (uint8_t[]){0xCC}, 1); // Skip ROM
        if(ret != ESP_OK){ ESP_LOGE(TAG, "Skip ROM failed (verify)"); return false; }
        ret = bus->write_bytes(bus, buffer, 1); // Write
        if(ret != ESP_OK){ ESP_LOGE(TAG, "Write 0xAA failed"); return false; }
        ret = bus->read_bytes(bus, &buffer[1], DS2431_CMD_SIZE); // Read TA1, TA2, E/S, scratchpad
        if(ret != ESP_OK){ ESP_LOGE(TAG, "Read scratchpad failed"); return false; }

        if (buffer[3] != DS2431_PF_MASK) {
            error_count ++;
            ESP_LOGE(TAG, "Failed to DS2431_PF_MASK");
            return false;
        }
        break;
    } while(error_count < DS2431_READ_RETRY);
    // Prepare buffer data
    buffer[0] = 0x55;

    //Copy scratchpad
    //Read scratchpad to compare with the data sent
    ret = bus->reset(bus);
    if(ret != ESP_OK){
        ESP_LOGE(TAG, "Failed to reset 1-Wire bus when Copy scratchpad");
            return false;
    }
    ret = bus->write_bytes(bus, (uint8_t[]){0xCC}, 1); // Skip ROM
    if(ret != ESP_OK){ ESP_LOGE(TAG, "Skip ROM failed (copy)"); return false; }
    ret = bus->write_bytes(bus, buffer, DS2431_CMD_SIZE + 1); // Send authorization code (TA1, TA2, E/S)
    if(ret != ESP_OK){ ESP_LOGE(TAG, "Send auth code failed"); return false; }

    vTaskDelay(20 / portTICK_PERIOD_MS);     // tick始终周期是10ms，这里为20ms，默认写入复制时间为12.5ms

    uint8_t res;
    ret = bus->read_bytes(bus, &res, 1); // Read response byte
    if(ret != ESP_OK){ ESP_LOGE(TAG, "Read response failed"); return false; }
    if (res != 0xAA ) {
        ESP_LOGE(TAG, "Failed to verify copy scratchpad response");
        return false;
    }

    return true;
}


//  写id，必须先发送写暂存器命令和地址，然后发送数据，芯片会自动发回CRC，我们可以读回CRC进行验证暂存器里的数据是否正确
//  然后发送 0xAA 读取校验数据（地址和状态字节）
//  然后根据地址和状态字节判断是否需要再次读取暂存器数据进行验证，最多重试3次
uint8_t ds2431_read(){

    uint8_t buffer;
    uint16_t address = 0;  //  写入的内存地址，DS2431的EEPROM地址范围是0x0000-0x00FF，只写入第一行（0x0000-0x0007）

    esp_err_t ret = bus->reset(bus);
    if(ret != ESP_OK){
        ESP_LOGE(TAG, "Failed to reset 1-Wire bus when starting read operation");
        return 0;
    }
    ret = bus->write_bytes(bus, (uint8_t[]){0xCC}, 1); // Skip ROM
    if(ret != ESP_OK){ ESP_LOGE(TAG, "Skip ROM failed (read)"); return 0; }
    ret = bus->write_bytes(bus, (uint8_t[]){0xF0}, 1); // 读寄存器
    if(ret != ESP_OK){ ESP_LOGE(TAG, "Write 0xF0 failed"); return 0; }
    ret = bus->write_bytes(bus, (uint8_t[]){address&0xFF}, 1);      // 地址低位
    if(ret != ESP_OK){ ESP_LOGE(TAG, "Write addr low failed"); return 0; }
    ret = bus->write_bytes(bus, (uint8_t[]){(address>>8)&0xFF}, 1); // 地址高位
    if(ret != ESP_OK){ ESP_LOGE(TAG, "Write addr high failed"); return 0; }

    ret = bus->read_bytes(bus, &buffer, 1); // 读回数据
    if(ret != ESP_OK){ ESP_LOGE(TAG, "Read data failed"); return 0; }

    return buffer;
}

