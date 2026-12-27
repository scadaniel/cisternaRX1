#include "sh1106_i2c.h"
#include <string.h>
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG_OLED = "SH1106_I2C";

static const uint8_t FONT5X7[][5] = {
    {0x00,0x00,0x00,0x00,0x00}, /* 32 ' ' */
    {0x00,0x00,0x5F,0x00,0x00}, /* 33 '!' */
    {0x00,0x07,0x00,0x07,0x00}, /* 34 '"' */
    {0x14,0x7F,0x14,0x7F,0x14}, /* 35 '#' */
    {0x24,0x2A,0x7F,0x2A,0x12}, /* 36 '$' */
    {0x23,0x13,0x08,0x64,0x62}, /* 37 '%' */
    {0x36,0x49,0x55,0x22,0x50}, /* 38 '&' */
    {0x00,0x05,0x03,0x00,0x00}, /* 39 '\'' */
    {0x00,0x1C,0x22,0x41,0x00}, /* 40 '(' */
    {0x00,0x41,0x22,0x1C,0x00}, /* 41 ')' */
    {0x14,0x08,0x3E,0x08,0x14}, /* 42 '*' */
    {0x08,0x08,0x3E,0x08,0x08}, /* 43 '+' */
    {0x00,0x50,0x30,0x00,0x00}, /* 44 ',' */
    {0x08,0x08,0x08,0x08,0x08}, /* 45 '-' */
    {0x00,0x60,0x60,0x00,0x00}, /* 46 '.' */
    {0x20,0x10,0x08,0x04,0x02}, /* 47 '/' */
    {0x3E,0x51,0x49,0x45,0x3E}, /* 48 '0' */
    {0x00,0x42,0x7F,0x40,0x00}, /* 49 '1' */
    {0x42,0x61,0x51,0x49,0x46}, /* 50 '2' */
    {0x21,0x41,0x45,0x4B,0x31}, /* 51 '3' */
    {0x18,0x14,0x12,0x7F,0x10}, /* 52 '4' */
    {0x27,0x45,0x45,0x45,0x39}, /* 53 '5' */
    {0x3C,0x4A,0x49,0x49,0x30}, /* 54 '6' */
    {0x01,0x71,0x09,0x05,0x03}, /* 55 '7' */
    {0x36,0x49,0x49,0x49,0x36}, /* 56 '8' */
    {0x06,0x49,0x49,0x29,0x1E}, /* 57 '9' */
    {0x00,0x36,0x36,0x00,0x00}, /* 58 ':' */
    {0x00,0x56,0x36,0x00,0x00}, /* 59 ';' */
    {0x08,0x14,0x22,0x41,0x00}, /* 60 '<' */
    {0x14,0x14,0x14,0x14,0x14}, /* 61 '=' */
    {0x00,0x41,0x22,0x14,0x08}, /* 62 '>' */
    {0x02,0x01,0x51,0x09,0x06}, /* 63 '?' */
    {0x32,0x49,0x79,0x41,0x3E}, /* 64 '@' */
    {0x7E,0x11,0x11,0x11,0x7E}, /* 65 'A' */
    {0x7F,0x49,0x49,0x49,0x36}, /* 66 'B' */
    {0x3E,0x41,0x41,0x41,0x22}, /* 67 'C' */
    {0x7F,0x41,0x41,0x22,0x1C}, /* 68 'D' */
    {0x7F,0x49,0x49,0x49,0x41}, /* 69 'E' */
    {0x7F,0x09,0x09,0x09,0x01}, /* 70 'F' */
    {0x3E,0x41,0x49,0x49,0x7A}, /* 71 'G' */
    {0x7F,0x08,0x08,0x08,0x7F}, /* 72 'H' */
    {0x00,0x41,0x7F,0x41,0x00}, /* 73 'I' */
    {0x20,0x40,0x41,0x3F,0x01}, /* 74 'J' */
    {0x7F,0x08,0x14,0x22,0x41}, /* 75 'K' */
    {0x7F,0x40,0x40,0x40,0x40}, /* 76 'L' */
    {0x7F,0x02,0x0C,0x02,0x7F}, /* 77 'M' */
    {0x7F,0x04,0x08,0x10,0x7F}, /* 78 'N' */
    {0x3E,0x41,0x41,0x41,0x3E}, /* 79 'O' */
    {0x7F,0x09,0x09,0x09,0x06}, /* 80 'P' */
    {0x3E,0x41,0x51,0x21,0x5E}, /* 81 'Q' */
    {0x7F,0x09,0x19,0x29,0x46}, /* 82 'R' */
    {0x46,0x49,0x49,0x49,0x31}, /* 83 'S' */
    {0x01,0x01,0x7F,0x01,0x01}, /* 84 'T' */
    {0x3F,0x40,0x40,0x40,0x3F}, /* 85 'U' */
    {0x1F,0x20,0x40,0x20,0x1F}, /* 86 'V' */
    {0x3F,0x40,0x38,0x40,0x3F}, /* 87 'W' */
    {0x63,0x14,0x08,0x14,0x63}, /* 88 'X' */
    {0x07,0x08,0x70,0x08,0x07}, /* 89 'Y' */
    {0x61,0x51,0x49,0x45,0x43}, /* 90 'Z' */
    {0x00,0x7F,0x41,0x41,0x00}, /* 91 '[' */
    {0x02,0x04,0x08,0x10,0x20}, /* 92 '\\' */
    {0x00,0x41,0x41,0x7F,0x00}, /* 93 ']' */
    {0x04,0x02,0x01,0x02,0x04}, /* 94 '^' */
    {0x40,0x40,0x40,0x40,0x40}, /* 95 '_' */
};

static esp_err_t write_prefixed(sh1106_i2c_t *oled, uint8_t ctrl, const uint8_t *buf, size_t len) {
    if (!oled || !oled->dev || !buf) return ESP_ERR_INVALID_ARG;
    if (ctrl != 0x00 && ctrl != 0x40) return ESP_ERR_INVALID_ARG;
    if (len == 0 || len > OLED_W) return ESP_ERR_INVALID_SIZE;

    uint8_t tmp[1 + OLED_W];
    tmp[0] = ctrl;
    memcpy(&tmp[1], buf, len);
    return i2c_master_transmit(oled->dev, tmp, len + 1, 200);
}

static esp_err_t send_cmd(sh1106_i2c_t *oled, uint8_t c) {
    return write_prefixed(oled, 0x00, &c, 1);
}

static void cleanup_bus(sh1106_i2c_t *oled) {
    if (oled->dev) {
        i2c_master_bus_rm_device(oled->dev);
        oled->dev = NULL;
    }
    if (oled->bus) {
        i2c_del_master_bus(oled->bus);
        oled->bus = NULL;
    }
}

esp_err_t sh1106_i2c_init(sh1106_i2c_t *oled, const sh1106_i2c_cfg_t *cfg) {
    if (!oled || !cfg) return ESP_ERR_INVALID_ARG;
    memset(oled, 0, sizeof(*oled));

    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = cfg->port,
        .sda_io_num = cfg->pin_sda,
        .scl_io_num = cfg->pin_scl,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    esp_err_t err = i2c_new_master_bus(&bus_cfg, &oled->bus);
    if (err != ESP_OK) {
        ESP_LOGE(TAG_OLED, "i2c_new_master_bus fallo: %s", esp_err_to_name(err));
        return err;
    }

    uint8_t addr = cfg->addr ? cfg->addr : 0x3C;
    uint32_t clk_hz = cfg->clk_hz ? cfg->clk_hz : 100000;

    if (i2c_master_probe(oled->bus, addr, 100) != ESP_OK) {
        uint8_t alt = (addr == 0x3C) ? 0x3D : 0x3C;
        if (i2c_master_probe(oled->bus, alt, 100) == ESP_OK) {
            ESP_LOGW(TAG_OLED, "OLED detectado en 0x%02X (en lugar de 0x%02X)", alt, addr);
            addr = alt;
        } else {
            ESP_LOGW(TAG_OLED, "No responde ni 0x3C ni 0x3D en SDA=%d SCL=%d", cfg->pin_sda, cfg->pin_scl);
            cleanup_bus(oled);
            return ESP_ERR_NOT_FOUND;
        }
    }

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr,
        .scl_speed_hz = clk_hz,
    };
    err = i2c_master_bus_add_device(oled->bus, &dev_cfg, &oled->dev);
    if (err != ESP_OK) {
        ESP_LOGE(TAG_OLED, "i2c_master_bus_add_device fallo: %s", esp_err_to_name(err));
        cleanup_bus(oled);
        return err;
    }

    vTaskDelay(pdMS_TO_TICKS(50));

    const uint8_t init_cmds[] = {
        0xAE,       // Display OFF
        0xD5, 0x80, // Clock divide
        0xA8, 0x3F, // Multiplex 1/64
        0xD3, 0x00, // Display offset 0
        0x40,       // Start line 0
        0xAD, 0x8B, // Charge pump ON
        0xA1,       // Segment remap
        0xC8,       // COM scan direction
        0xDA, 0x12, // COM pins
        0x81, 0x80, // Contrast
        0xD9, 0x1F, // Pre-charge
        0xDB, 0x40, // VCOMH deselect
        0xA6,       // Normal display
        0xAF        // Display ON
    };

    for (size_t i = 0; i < sizeof(init_cmds); i++) {
        err = send_cmd(oled, init_cmds[i]);
        if (err != ESP_OK) {
            ESP_LOGE(TAG_OLED, "Fallo cmd 0x%02X (idx %u): %s",
                     init_cmds[i], (unsigned)i, esp_err_to_name(err));
            cleanup_bus(oled);
            return err;
        }
    }

    sh1106_i2c_clear(oled);
    sh1106_i2c_flush(oled);
    return ESP_OK;
}

void sh1106_i2c_clear(sh1106_i2c_t *oled) {
    if (!oled) return;
    memset(oled->fb, 0, sizeof(oled->fb));
}

void sh1106_i2c_flush(sh1106_i2c_t *oled) {
    if (!oled || !oled->dev) return;

    uint8_t col_lo = (uint8_t)(0x00 | (SH1106_COL_OFFSET & 0x0F));
    uint8_t col_hi = (uint8_t)(0x10 | ((SH1106_COL_OFFSET >> 4) & 0x0F));

    for (uint8_t page = 0; page < OLED_PAGES; page++) {
        if (send_cmd(oled, (uint8_t)(0xB0 | page)) != ESP_OK) return;
        if (send_cmd(oled, col_lo) != ESP_OK) return;
        if (send_cmd(oled, col_hi) != ESP_OK) return;
        if (write_prefixed(oled, 0x40, &oled->fb[page * OLED_W], OLED_W) != ESP_OK) return;
    }
}

void sh1106_i2c_pixel(sh1106_i2c_t *oled, int x, int y, bool on) {
    if (!oled || x < 0 || x >= OLED_W || y < 0 || y >= OLED_H) return;
    uint8_t *p = &oled->fb[(y / 8) * OLED_W + x];
    uint8_t mask = (uint8_t)(1U << (y & 7));
    if (on) *p |= mask;
    else    *p &= (uint8_t)~mask;
}

void sh1106_i2c_hline(sh1106_i2c_t *oled, int x, int y, int w, bool on) {
    for (int i = 0; i < w; i++) sh1106_i2c_pixel(oled, x + i, y, on);
}

void sh1106_i2c_vline(sh1106_i2c_t *oled, int x, int y, int h, bool on) {
    for (int i = 0; i < h; i++) sh1106_i2c_pixel(oled, x, y + i, on);
}

void sh1106_i2c_rect(sh1106_i2c_t *oled, int x, int y, int w, int h, bool on) {
    sh1106_i2c_hline(oled, x, y, w, on);
    sh1106_i2c_hline(oled, x, y + h - 1, w, on);
    sh1106_i2c_vline(oled, x, y, h, on);
    sh1106_i2c_vline(oled, x + w - 1, y, h, on);
}

void sh1106_i2c_fill_rect(sh1106_i2c_t *oled, int x, int y, int w, int h, bool on) {
    for (int j = 0; j < h; j++) sh1106_i2c_hline(oled, x, y + j, w, on);
}

static char norm_char(char c) {
    if (c >= 'a' && c <= 'z') return (char)(c - 'a' + 'A');
    return c;
}

void sh1106_i2c_text(sh1106_i2c_t *oled, int x, int y, const char *s, bool on) {
    if (!oled || !s) return;
    int cx = x;
    while (*s) {
        char c = norm_char(*s++);
        if (c < 32 || c > 95) c = '?';
        const uint8_t *glyph = FONT5X7[c - 32];
        for (int col = 0; col < 5; col++) {
            uint8_t bits = glyph[col];
            for (int row = 0; row < 7; row++) {
                if (bits & (1U << row)) {
                    sh1106_i2c_pixel(oled, cx + col, y + row, on);
                }
            }
        }
        cx += 6;
    }
}