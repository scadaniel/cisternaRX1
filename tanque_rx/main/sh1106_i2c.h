#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "driver/gpio.h"
#include "driver/i2c_master.h"

#define OLED_W 128
#define OLED_H 64
#define OLED_PAGES (OLED_H / 8)
#define SH1106_COL_OFFSET 2

typedef struct {
    i2c_port_num_t port;
    gpio_num_t pin_sda;
    gpio_num_t pin_scl;
    uint8_t addr;
    uint32_t clk_hz;
} sh1106_i2c_cfg_t;

typedef struct {
    i2c_master_bus_handle_t bus;
    i2c_master_dev_handle_t dev;
    uint8_t fb[OLED_W * OLED_PAGES];
} sh1106_i2c_t;

esp_err_t sh1106_i2c_init(sh1106_i2c_t *oled, const sh1106_i2c_cfg_t *cfg);
void sh1106_i2c_clear(sh1106_i2c_t *oled);
void sh1106_i2c_flush(sh1106_i2c_t *oled);

void sh1106_i2c_pixel(sh1106_i2c_t *oled, int x, int y, bool on);
void sh1106_i2c_hline(sh1106_i2c_t *oled, int x, int y, int w, bool on);
void sh1106_i2c_vline(sh1106_i2c_t *oled, int x, int y, int h, bool on);
void sh1106_i2c_rect(sh1106_i2c_t *oled, int x, int y, int w, int h, bool on);
void sh1106_i2c_fill_rect(sh1106_i2c_t *oled, int x, int y, int w, int h, bool on);
void sh1106_i2c_text(sh1106_i2c_t *oled, int x, int y, const char *s, bool on);