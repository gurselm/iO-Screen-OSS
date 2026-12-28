/* Stands in for the board when the screens are drawn on a PC. */
#pragma once
#include <stdbool.h>
#include "lvgl.h"
typedef struct { int lvgl_port_cfg; unsigned buffer_size; bool double_buffer; struct { bool buff_dma, buff_spiram; } flags; } bsp_display_cfg_t;
#define ESP_LVGL_PORT_INIT_CONFIG() 0
#define BSP_LCD_H_RES 320
#define CONFIG_BSP_LCD_DRAW_BUF_HEIGHT 20
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERROR_CHECK(x) do { if ((x) != ESP_OK) abort(); } while (0)
#include <stdlib.h>
lv_display_t *bsp_display_start_with_config(const bsp_display_cfg_t *c);
bool bsp_display_lock(unsigned ms);
void bsp_display_unlock(void);
int bsp_display_brightness_set(int percent);
