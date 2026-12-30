#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "nvs_flash.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "esp_now.h"
#include "esp_http_server.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "protocol.h"
#include "sh1106_i2c.h"

#define TAG "TANQUE_RX"

/* Pinout ESP32-C3 alineado al nuevo cableado (entradas con optoacoplador + pull-up) */
#define PIN_BOYA_CISTERNA  GPIO_NUM_4
#define PIN_BTN_MANUAL     GPIO_NUM_3
#define PIN_RELE_BOMBA     GPIO_NUM_0
#define PIN_LED_LINK       GPIO_NUM_21
#define PIN_I2C_SCL        GPIO_NUM_7
#define PIN_I2C_SDA        GPIO_NUM_10

#define AP_SSID            "CisternaCtrl"
#define AP_PASS            "12345678"

typedef struct {
    nivel_t  arriba;
    nivel_t  cisterna;
    bool     link_ok;
    bool     bomba_on;
    bool     manual_force;
    uint32_t last_rx_ms;
    uint32_t last_seq;
    uint32_t rx_ok;
    uint32_t rx_lost;
} system_state_t;

static system_state_t g_state = {
    .arriba = NIVEL_MAX,
    .cisterna = NIVEL_MIN,
    .link_ok = false,
    .bomba_on = false,
    .manual_force = false,
    .last_rx_ms = 0,
    .last_seq = 0,
    .rx_ok = 0,
    .rx_lost = 0
};

static SemaphoreHandle_t g_mutex;

/* ===================== HTML EMBEBIDO DEL WEB SERVER ===================== */
static const char INDEX_HTML[] =
"<!DOCTYPE html><html lang='es'><head><meta charset='UTF-8'>"
"<meta name='viewport' content='width=device-width,initial-scale=1'>"
"<title>Control de Tanques</title>"
"<style>"
"body{font-family:Arial,sans-serif;background:#0f172a;color:#e2e8f0;margin:0;padding:16px;text-align:center}"
".card{background:#1e293b;border-radius:12px;padding:16px;margin:10px auto;max-width:420px;box-shadow:0 4px 12px rgba(0,0,0,.35)}"
"h1{font-size:20px;margin:0 0 12px;color:#38bdf8}"
".row{display:flex;justify-content:space-between;padding:10px 0;border-bottom:1px solid #334155;font-size:16px}"
".badge{padding:4px 10px;border-radius:999px;font-weight:bold;font-size:14px}"
".ok{background:#16a34a;color:#fff}.warn{background:#dc2626;color:#fff}"
".info{background:#2563eb;color:#fff}.off{background:#475569;color:#fff}"
"button{width:100%;padding:14px;border:none;border-radius:10px;font-size:16px;font-weight:bold;margin-top:14px;cursor:pointer}"
".btn-on{background:#f59e0b;color:#111827}.btn-auto{background:#38bdf8;color:#0f172a}"
"small{color:#94a3b8;display:block;margin-top:8px}"
"</style></head><body>"
"<div class='card'><h1>Control de Tanque y Cisterna</h1>"
"<div class='row'><span>Tanque Arriba</span><span id='arriba' class='badge off'>--</span></div>"
"<div class='row'><span>Cisterna Abajo</span><span id='cisterna' class='badge off'>--</span></div>"
"<div class='row'><span>Bomba</span><span id='bomba' class='badge off'>--</span></div>"
"<div class='row'><span>Modo</span><span id='modo' class='badge info'>--</span></div>"
"<div class='row'><span>Enlace ESP-NOW</span><span id='link' class='badge warn'>--</span></div>"
"<div class='row'><span>Paquetes RX / Perdidos</span><span id='pkts' class='badge off'>0 / 0</span></div>"
"<button id='btn' class='btn-on' onclick='toggleManual()'>Cargando...</button>"
"<small id='info'>Actualizando...</small>"
"</div>"
"<script>"
"let isManual=false;"
"async function upd(){"
"  try{"
"    const r=await fetch('/api/status');"
"    const d=await r.json();"
"    const elA=document.getElementById('arriba');"
"    elA.textContent=d.arriba; elA.className='badge '+(d.arriba==='MAX'?'ok':'warn');"
"    const elC=document.getElementById('cisterna');"
"    elC.textContent=d.cisterna; elC.className='badge '+(d.cisterna==='MAX'?'ok':'warn');"
"    const elB=document.getElementById('bomba');"
"    elB.textContent=d.bomba?'ENCENDIDA':'APAGADA'; elB.className='badge '+(d.bomba?'ok':'off');"
"    isManual=d.manual;"
"    const elM=document.getElementById('modo');"
"    elM.textContent=d.manual?'MANUAL FORZADO':'AUTOMÁTICO'; elM.className='badge '+(d.manual?'btn-on':'info');"
"    const elL=document.getElementById('link');"
"    elL.textContent=d.link_ok?('OK ('+d.age_s+'s)'):'SIN ENLACE (>30s)';"
"    elL.className='badge '+(d.link_ok?'ok':'warn');"
"    document.getElementById('pkts').textContent=d.rx_ok+' / '+d.rx_lost;"
"    const btn=document.getElementById('btn');"
"    if(d.manual){btn.textContent='Volver a AUTOMÁTICO';btn.className='btn-auto';}"
"    else{btn.textContent='Forzar MANUAL (ignora cisterna)';btn.className='btn-on';}"
"    document.getElementById('info').textContent='Último seq: '+d.seq+' | Corta si Arriba=MAX o Sin Enlace';"
"  }catch(e){document.getElementById('info').textContent='Sin conexión con ESP32';}"
"}"
"async function toggleManual(){"
"  await fetch('/api/manual?state='+(isManual?0:1),{method:'POST'});"
"  upd();"
"}"
"upd(); setInterval(upd,2000);"
"</script></body></html>";

/* ===================== HANDLERS HTTP ===================== */
static esp_err_t index_get_handler(httpd_req_t *req) {
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, INDEX_HTML, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t status_get_handler(httpd_req_t *req) {
    char resp[256];
    uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000ULL);
    system_state_t snap;

    xSemaphoreTake(g_mutex, portMAX_DELAY);
    snap = g_state;
    xSemaphoreGive(g_mutex);

    uint32_t age_s = (snap.last_rx_ms == 0) ? 999 : (now_ms - snap.last_rx_ms) / 1000;
    snprintf(resp, sizeof(resp),
             "{\"arriba\":\"%s\",\"cisterna\":\"%s\",\"bomba\":%s,\"manual\":%s,\"link_ok\":%s,\"age_s\":%lu,\"seq\":%lu,\"rx_ok\":%lu,\"rx_lost\":%lu}",
             snap.arriba == NIVEL_MAX ? "MAX" : "MIN",
             snap.cisterna == NIVEL_MAX ? "MAX" : "MIN",
             snap.bomba_on ? "true" : "false",
             snap.manual_force ? "true" : "false",
             snap.link_ok ? "true" : "false",
             (unsigned long)age_s,
             (unsigned long)snap.last_seq,
             (unsigned long)snap.rx_ok,
             (unsigned long)snap.rx_lost);

    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, resp, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t manual_post_handler(httpd_req_t *req) {
    char query[32];
    char val[8];
    bool new_mode = false;

    if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK) {
        if (httpd_query_key_value(query, "state", val, sizeof(val)) == ESP_OK) {
            new_mode = (val[0] == '1');
        }
    }

    xSemaphoreTake(g_mutex, portMAX_DELAY);
    g_state.manual_force = new_mode;
    xSemaphoreGive(g_mutex);

    ESP_LOGI(TAG, "Web: manual_force = %d", new_mode);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, "{\"ok\":true}", HTTPD_RESP_USE_STRLEN);
}

static void start_webserver(void) {
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    httpd_handle_t server = NULL;
    if (httpd_start(&server, &config) == ESP_OK) {
        httpd_uri_t uri_index  = { .uri = "/",           .method = HTTP_GET,  .handler = index_get_handler };
        httpd_uri_t uri_status = { .uri = "/api/status", .method = HTTP_GET,  .handler = status_get_handler };
        httpd_uri_t uri_manual = { .uri = "/api/manual", .method = HTTP_POST, .handler = manual_post_handler };
        httpd_register_uri_handler(server, &uri_index);
        httpd_register_uri_handler(server, &uri_status);
        httpd_register_uri_handler(server, &uri_manual);
    }
}

/* ===================== ESP-NOW RX CALLBACK ===================== */
static void espnow_recv_cb(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
    (void)info;
    if (len != sizeof(tank_packet_t)) return;
    tank_packet_t pkt;
    memcpy(&pkt, data, sizeof(pkt));

    if (xSemaphoreTake(g_mutex, pdMS_TO_TICKS(50)) == pdTRUE) {
        if (g_state.last_rx_ms != 0 && pkt.seq > (g_state.last_seq + 1)) {
            g_state.rx_lost += (pkt.seq - g_state.last_seq - 1);
        }
        g_state.rx_ok++;
        g_state.arriba     = (pkt.nivel_arriba == NIVEL_MAX) ? NIVEL_MAX : NIVEL_MIN;
        g_state.last_seq   = pkt.seq;
        g_state.last_rx_ms = (uint32_t)(esp_timer_get_time() / 1000ULL);
        g_state.link_ok    = true;
        xSemaphoreGive(g_mutex);
    }
}

/* ===================== INICIALIZACIÓN HARDWARE Y WIFI ===================== */
static void gpio_init_rx(void) {
    gpio_config_t in_conf = {
        .pin_bit_mask = (1ULL << PIN_BOYA_CISTERNA) | (1ULL << PIN_BTN_MANUAL),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,      /* Optoacoplador colector abierto: 0 = activo */
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };
    ESP_ERROR_CHECK(gpio_config(&in_conf));

    gpio_config_t out_conf = {
        .pin_bit_mask = (1ULL << PIN_RELE_BOMBA) | (1ULL << PIN_LED_LINK),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };
    ESP_ERROR_CHECK(gpio_config(&out_conf));
    gpio_set_level(PIN_RELE_BOMBA, 0);
    gpio_set_level(PIN_LED_LINK, 0);
}

static void wifi_ap_espnow_init_rx(void) {
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_ap();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));

    wifi_config_t ap_cfg = {
        .ap = {
            .ssid = AP_SSID,
            .ssid_len = strlen(AP_SSID),
            .channel = ESPNOW_CHANNEL,
            .password = AP_PASS,
            .max_connection = 4,
            .authmode = WIFI_AUTH_WPA_WPA2_PSK
        }
    };

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap_cfg));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_ERROR_CHECK(esp_wifi_set_channel(ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE));

    ESP_ERROR_CHECK(esp_now_init());
    ESP_ERROR_CHECK(esp_now_register_recv_cb(espnow_recv_cb));
}

/* ===================== DIBUJO ANIMADO EN OLED SH1106 ===================== */
static void draw_antenna_icon(sh1106_i2c_t *d, int x, int y, bool link_ok, uint8_t frame) {
    sh1106_i2c_vline(d, x, y + 3, 5, true);
    sh1106_i2c_pixel(d, x - 1, y + 3, true);
    sh1106_i2c_pixel(d, x + 1, y + 3, true);

    if (!link_ok) {
        sh1106_i2c_hline(d, x + 4, y + 4, 4, true);
        sh1106_i2c_vline(d, x + 5, y + 3, 3, true);
        return;
    }

    int wave = frame % 3;
    sh1106_i2c_pixel(d, x + 3, y + 3, true);
    sh1106_i2c_pixel(d, x + 3, y + 4, true);
    if (wave >= 1) sh1106_i2c_vline(d, x + 5, y + 2, 4, true);
    if (wave >= 2) sh1106_i2c_vline(d, x + 7, y + 1, 6, true);
}

static void draw_tank_mini(sh1106_i2c_t *d, int x, int y, nivel_t nivel, const char *lbl) {
    const int w = 24, h = 22;
    sh1106_i2c_hline(d, x + 8, y - 2, 8, true);
    sh1106_i2c_rect(d, x, y, w, h, true);

    if (nivel == NIVEL_MAX) {
        sh1106_i2c_fill_rect(d, x + 2, y + 4, w - 4, h - 6, true);
        sh1106_i2c_hline(d, x + 3, y + 3, w - 6, true);
    } else {
        sh1106_i2c_fill_rect(d, x + 2, y + h - 6, w - 4, 4, true);
        for (int px = x + 3; px < x + w - 3; px += 3) {
            sh1106_i2c_pixel(d, px, y + 5, true);
        }
    }
    sh1106_i2c_text(d, x + 3, y + h + 2, lbl, true);
    sh1106_i2c_text(d, x + 3, y + h + 10, nivel == NIVEL_MAX ? "MAX" : "MIN", true);
}

static void draw_pump_animated(sh1106_i2c_t *d, int cx, int cy, bool on, uint8_t frame) {
    sh1106_i2c_rect(d, cx - 11, cy - 10, 22, 20, true);
    sh1106_i2c_hline(d, cx - 13, cy + 10, 27, true);

    if (on) {
        switch (frame % 4) {
            case 0:
                sh1106_i2c_hline(d, cx - 7, cy, 15, true);
                sh1106_i2c_vline(d, cx, cy - 7, 15, true);
                break;
            case 1:
                for (int i = -6; i <= 6; i++) {
                    sh1106_i2c_pixel(d, cx + i, cy + i, true);
                    sh1106_i2c_pixel(d, cx + i, cy - i, true);
                }
                break;
            case 2:
                sh1106_i2c_hline(d, cx - 7, cy, 15, true);
                sh1106_i2c_vline(d, cx, cy - 7, 15, true);
                sh1106_i2c_pixel(d, cx - 2, cy - 2, false);
                sh1106_i2c_pixel(d, cx + 2, cy + 2, false);
                break;
            default:
                for (int i = -5; i <= 5; i++) {
                    sh1106_i2c_pixel(d, cx + i, cy + i, true);
                    sh1106_i2c_pixel(d, cx + i, cy - i, true);
                }
                break;
        }
        sh1106_i2c_text(d, cx - 5, cy + 13, "ON", true);
    } else {
        sh1106_i2c_hline(d, cx - 6, cy, 13, true);
        sh1106_i2c_vline(d, cx, cy - 6, 13, true);
        sh1106_i2c_text(d, cx - 8, cy + 13, "OFF", true);
    }
}

static void draw_flow_dots(sh1106_i2c_t *d, int x_start, int x_end, int y, bool active, uint8_t frame) {
    sh1106_i2c_hline(d, x_start, y, x_end - x_start, true);
    if (!active) return;
    int span = x_end - x_start - 2;
    if (span > 0) {
        int pos = x_start + 1 + ((frame * 3) % span);
        sh1106_i2c_fill_rect(d, pos, y - 1, 3, 3, true);
    }
}

static void draw_dashboard_oled(sh1106_i2c_t *d, const system_state_t *s, uint32_t age_s, uint8_t frame) {
    sh1106_i2c_clear(d);

    sh1106_i2c_text(d, 0, 1, s->manual_force ? "MOD:MAN" : "MOD:AUT", true);
    draw_antenna_icon(d, 74, 0, s->link_ok, frame);

    char age_buf[12];
    if (s->link_ok) {
        snprintf(age_buf, sizeof(age_buf), "%lus", (unsigned long)age_s);
        sh1106_i2c_text(d, 96, 1, age_buf, true);
    } else {
        sh1106_i2c_text(d, 88, 1, "NO-RX", true);
    }
    sh1106_i2c_hline(d, 0, 10, 128, true);

    draw_tank_mini(d, 2, 15, s->cisterna, "CIS");
    draw_flow_dots(d, 27, 52, 25, s->bomba_on, frame);
    draw_pump_animated(d, 64, 25, s->bomba_on, frame);
    draw_flow_dots(d, 76, 101, 25, s->bomba_on, frame);
    draw_tank_mini(d, 102, 15, s->arriba, "ARR");

    sh1106_i2c_hline(d, 0, 52, 128, true);
    char foot[24];
    snprintf(foot, sizeof(foot), "RX:%lu L:%lu %s",
             (unsigned long)s->rx_ok,
             (unsigned long)s->rx_lost,
             s->link_ok ? "OK" : "FAIL");
    sh1106_i2c_text(d, 0, 55, foot, true);

    sh1106_i2c_flush(d);
}

/* ===================== TAREAS FREERTOS ===================== */
static void task_button_manual(void *pv) {
    (void)pv;
    int last_level = 1;
    while (1) {
        int lvl = gpio_get_level(PIN_BTN_MANUAL); /* 0 = opto activo, 1 = reposo */
        if (last_level == 1 && lvl == 0) {
            vTaskDelay(pdMS_TO_TICKS(50));
            if (gpio_get_level(PIN_BTN_MANUAL) == 0) {
                xSemaphoreTake(g_mutex, portMAX_DELAY);
                g_state.manual_force = !g_state.manual_force;
                ESP_LOGI(TAG, "Pulsador opto activo (GPIO3=0): manual_force = %d", g_state.manual_force);
                xSemaphoreGive(g_mutex);
                while (gpio_get_level(PIN_BTN_MANUAL) == 0) {
                    vTaskDelay(pdMS_TO_TICKS(40));
                }
                lvl = 1;
            }
        }
        last_level = lvl;
        vTaskDelay(pdMS_TO_TICKS(60));
    }
}

static void task_control_bomba(void *pv) {
    (void)pv;
    uint32_t blink_cnt = 0;

    while (1) {
        uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000ULL);
        nivel_t cisterna_actual = (gpio_get_level(PIN_BOYA_CISTERNA) == 0) ? NIVEL_MAX : NIVEL_MIN;

        xSemaphoreTake(g_mutex, portMAX_DELAY);
        g_state.cisterna = cisterna_actual;

        if (g_state.last_rx_ms == 0 || (now_ms - g_state.last_rx_ms) > LINK_TIMEOUT_MS) {
            g_state.link_ok = false;
        }

        bool permiso_seguridad = (g_state.link_ok && g_state.arriba == NIVEL_MIN);
        bool encender = false;

        if (permiso_seguridad) {
            if (g_state.manual_force) {
                encender = true;
            } else {
                encender = (g_state.cisterna == NIVEL_MAX);
            }
        } else {
            if (g_state.arriba == NIVEL_MAX) {
                g_state.manual_force = false;
            }
            encender = false;
        }

        g_state.bomba_on = encender;
        gpio_set_level(PIN_RELE_BOMBA, encender ? 1 : 0);

        bool led_state = g_state.link_ok ? true : ((blink_cnt % 2) == 0);
        gpio_set_level(PIN_LED_LINK, led_state ? 1 : 0);
        xSemaphoreGive(g_mutex);

        blink_cnt++;
        vTaskDelay(pdMS_TO_TICKS(250));
    }
}

static void task_oled(void *pv) {
    (void)pv;
    sh1106_i2c_t oled;
    sh1106_i2c_cfg_t cfg = {
        .port = I2C_NUM_0,
        .pin_sda = PIN_I2C_SDA,
        .pin_scl = PIN_I2C_SCL,
        .addr = 0x3C,
        .clk_hz = 100000,
    };

    bool oled_ready = false;
    while (!oled_ready) {
        esp_err_t err = sh1106_i2c_init(&oled, &cfg);
        if (err == ESP_OK) {
            oled_ready = true;
            ESP_LOGI(TAG, "OLED SH1106 listo en SDA=%d SCL=%d", PIN_I2C_SDA, PIN_I2C_SCL);
        } else {
            ESP_LOGW(TAG, "OLED SH1106 no responde (%s), reintentando en 5s...", esp_err_to_name(err));
            vTaskDelay(pdMS_TO_TICKS(5000));
        }
    }

    system_state_t snap;
    uint8_t frame = 0;

    while (1) {
        uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000ULL);
        xSemaphoreTake(g_mutex, portMAX_DELAY);
        snap = g_state;
        xSemaphoreGive(g_mutex);

        uint32_t age_s = (snap.last_rx_ms == 0) ? 99 : (now_ms - snap.last_rx_ms) / 1000;
        draw_dashboard_oled(&oled, &snap, age_s, frame);

        frame++;
        vTaskDelay(pdMS_TO_TICKS(250));
    }
}

void app_main(void) {
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    g_mutex = xSemaphoreCreateMutex();
    gpio_init_rx();
    wifi_ap_espnow_init_rx();
    start_webserver();

    xTaskCreate(task_button_manual, "task_btn_manual", 2048, NULL, 4, NULL);
    xTaskCreate(task_control_bomba, "task_ctrl_bomba", 4096, NULL, 5, NULL);
    xTaskCreate(task_oled,          "task_oled",       4096, NULL, 3, NULL);
}