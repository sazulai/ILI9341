#include <Arduino.h>
#include <WiFi.h>
#include "Audio.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "freertos/queue.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_ili9341.h"
#include "esp_log.h"
#include "esp_spiffs.h"
#include "nvs_flash.h"
#include "cJSON.h"
#include "lvgl.h"
#include "esp_lvgl_port.h"

// Wrapper functions for linker errors
extern "C" {
    void __real_esp_log_write(esp_log_level_t level, const char *tag, const char *format, ...);
    void __real_esp_log_writev(esp_log_level_t level, const char *tag, const char *format, va_list args);

    void __wrap_esp_log_write(esp_log_level_t level, const char *tag, const char *format, ...) {
        va_list list;
        va_start(list, format);
        __real_esp_log_writev(level, tag, format, list);
        va_end(list);
    }

    void __wrap_esp_log_writev(esp_log_level_t level, const char *tag, const char *format, va_list args) {
        __real_esp_log_writev(level, tag, format, args);
    }
}

static const char *TAG = "RADIO";

// WiFi credentials (loaded from init.json, these are fallbacks)
#define DEFAULT_WIFI_SSID       "MDS"
#define DEFAULT_WIFI_PASSWORD   "43350605"
#define INIT_FILE               "/spiffs/init.json"

// Loaded WiFi credentials
static char wifi_ssid[64] = DEFAULT_WIFI_SSID;
static char wifi_password[64] = DEFAULT_WIFI_PASSWORD;

// I2S Pins
#define I2S_DOUT      6
#define I2S_BCLK      7
#define I2S_LRC       5

// ILI9341 Pin configuration
#define LCD_HOST        SPI2_HOST
#define PIN_NUM_MOSI    11
#define PIN_NUM_CLK     12
#define PIN_NUM_CS      10
#define PIN_NUM_DC      8
#define PIN_NUM_RST     9
#define PIN_NUM_BL      21

// Display resolution
#define LCD_H_RES       320
#define LCD_V_RES       240
#define LCD_SPI_FREQ_HZ (40 * 1000 * 1000)

// Rotary Encoder pins
#define ROTARY_ENCODER_DT_GPIO  GPIO_NUM_17
#define ROTARY_ENCODER_CLK_GPIO GPIO_NUM_18
#define ROTARY_ENCODER_SW_GPIO  GPIO_NUM_14

// Station list file path in SPIFFS
#define STATIONS_FILE   "/spiffs/radiolist.json"
#define MAX_STATIONS    50

// --- Type Definitions ---
typedef struct {
    char title[64];
    char genre[32];
    char url[256];
} radio_station_t;

typedef enum {
    ENCODER_EVENT_NONE,
    ENCODER_EVENT_UP,
    ENCODER_EVENT_DOWN,
    ENCODER_EVENT_PRESS
} encoder_event_t;

// --- Global Objects ---
Audio audio;
static radio_station_t stations[MAX_STATIONS];
static int station_count = 0;
static int current_station = 0;
static int current_volume = 15; // 0-30 range
static bool is_playing = false;

// --- RTOS Handles ---
static SemaphoreHandle_t lvgl_mutex = NULL;
static QueueHandle_t encoder_event_queue;

// --- LVGL Globals ---
static lv_disp_t *lvgl_disp = NULL;
static esp_lcd_panel_handle_t panel_handle = NULL;
static lv_group_t *g_group; // Currently active LVGL group

// Separate groups per screen
static lv_group_t *group_main_menu;
static lv_group_t *group_control_menu;
static lv_group_t *group_radio_list;
static lv_group_t *group_settings;
static lv_group_t *group_wifi_list;

// Screen containers
static lv_obj_t *screen_main_menu;
static lv_obj_t *screen_control_menu;
static lv_obj_t *screen_volume;
static lv_obj_t *screen_radio_list;
static lv_obj_t *screen_now_playing;
static lv_obj_t *screen_settings;
static lv_obj_t *screen_wifi_list;


// "Now Playing" UI elements
static lv_obj_t *lbl_np_station_num;
static lv_obj_t *lbl_np_station_name;
static lv_obj_t *lbl_np_genre;
static lv_obj_t *lbl_np_song_info;
static lv_obj_t *lbl_np_ip;
static lv_obj_t *lbl_np_volume;

// Volume screen label
static lv_obj_t *lbl_volume_value;

// --- Forward Declarations ---
static void create_main_menu();
static void create_control_menu();
static void create_volume_screen();
static void create_radio_list();
static void create_now_playing_screen();
static void create_settings_menu();
static void create_wifi_list();

static void play_station(int station_index);
static void set_volume(int vol);

// -----------------------------------------------------------------------------
// Audio Library Callbacks
// -----------------------------------------------------------------------------
void audio_info(const char *info) { ESP_LOGI("AUDIO", "info: %s", info); }
void audio_id3data(const char *info) { // "StreamTitle"
    ESP_LOGI("AUDIO", "id3data: %s", info);
    if(screen_now_playing && lv_disp_get_scr_act(lvgl_disp) == screen_now_playing) {
        lvgl_port_lock(0);
        lv_label_set_text(lbl_np_song_info, info);
        lvgl_port_unlock();
    }
}
void audio_showstation(const char *info) {
    ESP_LOGI("AUDIO", "station: %s", info);
    if(screen_now_playing && lv_disp_get_scr_act(lvgl_disp) == screen_now_playing) {
        lvgl_port_lock(0);
        lv_label_set_text(lbl_np_station_name, info);
        lvgl_port_unlock();
    }
}
void audio_showstreamtitle(const char *info) {
    ESP_LOGI("AUDIO", "streamtitle: %s", info);
    if(screen_now_playing && lv_disp_get_scr_act(lvgl_disp) == screen_now_playing) {
        lvgl_port_lock(0);
        lv_label_set_text(lbl_np_song_info, info);
        lvgl_port_unlock();
    }
}
void audio_eof_mp3(const char *info) { ESP_LOGI("AUDIO", "eof_mp3: %s", info); }

// Stubs for other callbacks
void audio_id3artist(const char *info) {}
void audio_id3album(const char *info) {}
void audio_id3title(const char *info) {}
void audio_eof_stream(const char *info) {}
void audio_bitrate(const char *info) {}
void audio_commercial(const char *info) {}
void audio_icyurl(const char *info) {}
void audio_icydescription(const char *info) {}
void audio_lasthost(const char *info) {}
void audio_icylogo(const char *info) {}


// -----------------------------------------------------------------------------
// Rotary Encoder ISR & Task
// -----------------------------------------------------------------------------
static void IRAM_ATTR rotary_isr_handler(void *arg) {
    // On falling edge of CLK, check DT to determine direction
    encoder_event_t event = (gpio_get_level(ROTARY_ENCODER_DT_GPIO) == 0) ? ENCODER_EVENT_UP : ENCODER_EVENT_DOWN;
    xQueueSendFromISR(encoder_event_queue, &event, NULL);
}

static void IRAM_ATTR switch_isr_handler(void *arg) {
    encoder_event_t event = ENCODER_EVENT_PRESS;
    xQueueSendFromISR(encoder_event_queue, &event, NULL);
}

void encoder_task(void *param) {
    encoder_event_t event;
    uint32_t last_press_time = 0;
    uint32_t last_rotate_time = 0;
    ESP_LOGI(TAG, "Encoder task started");

    while (1) {
        if (xQueueReceive(encoder_event_queue, &event, portMAX_DELAY)) {
            uint32_t now = xTaskGetTickCount() * portTICK_PERIOD_MS;

            // Debounce for press event
            if (event == ENCODER_EVENT_PRESS) {
                if (now - last_press_time < 300) {
                    continue;
                }
                last_press_time = now;
            }

            // Debounce for rotation events
            if (event == ENCODER_EVENT_UP || event == ENCODER_EVENT_DOWN) {
                if (now - last_rotate_time < 50) {
                    continue;
                }
                last_rotate_time = now;
            }

            ESP_LOGI(TAG, "Encoder event: %s",
                event == ENCODER_EVENT_UP ? "UP" :
                event == ENCODER_EVENT_DOWN ? "DOWN" : "PRESS");

            lvgl_port_lock(0);
            lv_disp_t *disp = lv_disp_get_default();
            lv_obj_t *focused_screen = lv_disp_get_scr_act(disp);

            // Special handling for volume screen
            if (focused_screen == screen_volume) {
                 if (event == ENCODER_EVENT_UP) {
                    ESP_LOGI(TAG, "Volume screen: UP event");
                    set_volume(current_volume + 1);
                 }
                 if (event == ENCODER_EVENT_DOWN) {
                    ESP_LOGI(TAG, "Volume screen: DOWN event");
                    set_volume(current_volume - 1);
                 }
                 if (event == ENCODER_EVENT_PRESS) {
                    ESP_LOGI(TAG, "Volume screen: PRESS event -> returning to control menu");
                    lv_scr_load(screen_control_menu);
                    g_group = group_control_menu;
                 }
            }
            // Special handling for now playing screen - volume control + back to main
            else if (focused_screen == screen_now_playing) {
                 if (event == ENCODER_EVENT_UP) {
                    ESP_LOGI(TAG, "Now playing: UP event - volume up");
                    set_volume(current_volume + 1);
                 }
                 if (event == ENCODER_EVENT_DOWN) {
                    ESP_LOGI(TAG, "Now playing: DOWN event - volume down");
                    set_volume(current_volume - 1);
                 }
                 if (event == ENCODER_EVENT_PRESS) {
                    ESP_LOGI(TAG, "Now playing: PRESS event -> stop and return to main menu");
                    audio.stopSong();
                    lv_scr_load(screen_main_menu);
                    g_group = group_main_menu;
                 }
            } else {
                // General menu navigation
                if (event == ENCODER_EVENT_UP) {
                    ESP_LOGI(TAG, "Menu navigation: focus prev");
                    lv_group_focus_prev(g_group);
                }
                if (event == ENCODER_EVENT_DOWN) {
                    ESP_LOGI(TAG, "Menu navigation: focus next");
                    lv_group_focus_next(g_group);
                }
                if (event == ENCODER_EVENT_PRESS) {
                    ESP_LOGI(TAG, "Menu navigation: PRESS event");
                    lv_obj_t* focused_obj = lv_group_get_focused(g_group);
                    if(focused_obj) {
                        ESP_LOGI(TAG, "Sending CLICKED event to focused object");
                        lv_event_send(focused_obj, LV_EVENT_CLICKED, NULL);
                    } else {
                        ESP_LOGI(TAG, "No object is focused in the group!");
                    }
                }
            }
            lvgl_port_unlock();
        }
    }
}


// -----------------------------------------------------------------------------
// UI Event Handlers
// -----------------------------------------------------------------------------
static void main_menu_event_handler(lv_event_t *e) {
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *obj = (lv_obj_t*)lv_event_get_target(e);
    if (code == LV_EVENT_CLICKED) {
        const char *txt = lv_list_get_btn_text(lv_obj_get_parent(obj), obj);
        ESP_LOGI(TAG, "main_menu_event_handler: Clicked on [%s]", txt);
        if (strcmp(txt, "Control") == 0) {
            lv_scr_load(screen_control_menu);
            g_group = group_control_menu;
        }
        else if (strcmp(txt, "Radio") == 0) {
            lv_scr_load(screen_radio_list);
            g_group = group_radio_list;
        }
        else if (strcmp(txt, "Settings") == 0) {
            lv_scr_load(screen_settings);
            g_group = group_settings;
        }
    }
}

static void control_menu_event_handler(lv_event_t *e) {
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *obj = (lv_obj_t*)lv_event_get_target(e);
    if (code == LV_EVENT_CLICKED) {
        const char *txt = lv_list_get_btn_text(lv_obj_get_parent(obj), obj);
        ESP_LOGI(TAG, "control_menu_event_handler: Clicked on [%s]", txt);
        if (strcmp(txt, "Volume") == 0) {
            lv_scr_load(screen_volume);
            // Volume screen has no focusable buttons, handled specially in encoder_task
        }
        else if (strcmp(txt, "Back") == 0) {
            lv_scr_load(screen_main_menu);
            g_group = group_main_menu;
        }
    }
}

static void radio_list_event_handler(lv_event_t *e) {
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *obj = (lv_obj_t*)lv_event_get_target(e);
    if (code == LV_EVENT_CLICKED) {
        const char *txt = lv_list_get_btn_text(lv_obj_get_parent(obj), obj);
        ESP_LOGI(TAG, "radio_list_event_handler: Clicked on [%s]", txt);
        int32_t idx = lv_obj_get_child_id(obj);
        if (idx < station_count) {
            play_station(idx);
            lv_scr_load(screen_now_playing);
            // Now playing screen - press goes back to radio list
        } else { // "Back" button
            lv_scr_load(screen_main_menu);
            g_group = group_main_menu;
        }
    }
}

static void now_playing_event_handler(lv_event_t *e) {
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_CLICKED) { // Any click on this screen goes back
        ESP_LOGI(TAG, "now_playing_event_handler: Screen clicked (back)");
        audio.stopSong();
        lv_scr_load(screen_radio_list);
        g_group = group_radio_list;
    }
}

static void settings_menu_event_handler(lv_event_t *e) {
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *obj = (lv_obj_t*)lv_event_get_target(e);
    if (code == LV_EVENT_CLICKED) {
        const char *txt = lv_list_get_btn_text(lv_obj_get_parent(obj), obj);
        ESP_LOGI(TAG, "settings_menu_event_handler: Clicked on [%s]", txt);
        if (strstr(txt, "SSID:") != NULL) {
            create_wifi_list();
            lv_scr_load(screen_wifi_list);
            g_group = group_wifi_list;
        }
        else if (strcmp(txt, "Back") == 0) {
            lv_scr_load(screen_main_menu);
            g_group = group_main_menu;
        }
    }
}

static void wifi_list_event_handler(lv_event_t *e) {
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *obj = (lv_obj_t*)lv_event_get_target(e);
    if (code == LV_EVENT_CLICKED) {
        const char *txt = lv_list_get_btn_text(lv_obj_get_parent(obj), obj);
        ESP_LOGI(TAG, "wifi_list_event_handler: Clicked on [%s]", txt);
        if (strcmp(txt, "Back") == 0) {
            lv_scr_load(screen_settings);
            g_group = group_settings;
        } else {
            // Save selected SSID with current password (user can update password in init.json)
            save_init_config(txt, wifi_password);
            ESP_LOGI(TAG, "Selected WiFi: %s - saved to init.json. Reboot to connect.", txt);

            // Reconnect with new SSID
            WiFi.disconnect();
            WiFi.begin(wifi_ssid, wifi_password);

            lv_scr_load(screen_settings);
            g_group = group_settings;
        }
    }
}

// -----------------------------------------------------------------------------
// UI Creation
// -----------------------------------------------------------------------------
void create_main_menu() {
    screen_main_menu = lv_obj_create(NULL);
    lv_obj_t *list = lv_list_create(screen_main_menu);
    lv_obj_set_size(list, LCD_H_RES, LCD_V_RES);
    lv_obj_center(list);

    group_main_menu = lv_group_create();

    lv_obj_t *btn;
    btn = lv_list_add_btn(list, NULL, "Control");
    lv_obj_add_event_cb(btn, main_menu_event_handler, LV_EVENT_CLICKED, NULL);
    lv_obj_set_style_bg_color(btn, lv_color_hex(0xFF0000), LV_STATE_FOCUSED); // Red background on focus
    lv_obj_set_style_text_color(btn, lv_color_hex(0xFFFFFF), LV_STATE_FOCUSED); // White text on focus
    lv_group_add_obj(group_main_menu, btn);

    btn = lv_list_add_btn(list, NULL, "Radio");
    lv_obj_add_event_cb(btn, main_menu_event_handler, LV_EVENT_CLICKED, NULL);
    lv_obj_set_style_bg_color(btn, lv_color_hex(0xFF0000), LV_STATE_FOCUSED);
    lv_obj_set_style_text_color(btn, lv_color_hex(0xFFFFFF), LV_STATE_FOCUSED);
    lv_group_add_obj(group_main_menu, btn);

    btn = lv_list_add_btn(list, NULL, "Settings");
    lv_obj_add_event_cb(btn, main_menu_event_handler, LV_EVENT_CLICKED, NULL);
    lv_obj_set_style_bg_color(btn, lv_color_hex(0xFF0000), LV_STATE_FOCUSED);
    lv_obj_set_style_text_color(btn, lv_color_hex(0xFFFFFF), LV_STATE_FOCUSED);
    lv_group_add_obj(group_main_menu, btn);
}

void create_control_menu() {
    screen_control_menu = lv_obj_create(NULL);
    lv_obj_t *list = lv_list_create(screen_control_menu);
    lv_obj_set_size(list, LCD_H_RES, LCD_V_RES);
    lv_obj_center(list);

    group_control_menu = lv_group_create();

    lv_obj_t *btn;
    btn = lv_list_add_btn(list, NULL, "Volume");
    lv_obj_add_event_cb(btn, control_menu_event_handler, LV_EVENT_CLICKED, NULL);
    lv_obj_set_style_bg_color(btn, lv_color_hex(0xFF0000), LV_STATE_FOCUSED);
    lv_obj_set_style_text_color(btn, lv_color_hex(0xFFFFFF), LV_STATE_FOCUSED);
    lv_group_add_obj(group_control_menu, btn);

    btn = lv_list_add_btn(list, NULL, "Back");
    lv_obj_add_event_cb(btn, control_menu_event_handler, LV_EVENT_CLICKED, NULL);
    lv_obj_set_style_bg_color(btn, lv_color_hex(0xFF0000), LV_STATE_FOCUSED);
    lv_obj_set_style_text_color(btn, lv_color_hex(0xFFFFFF), LV_STATE_FOCUSED);
    lv_group_add_obj(group_control_menu, btn);
}

void create_volume_screen() {
    screen_volume = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(screen_volume, lv_color_hex(0x000000), 0);
    
    lbl_volume_value = lv_label_create(screen_volume);
    lv_obj_set_style_text_font(lbl_volume_value, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(lbl_volume_value, lv_color_hex(0xFFFFFF), 0);
    lv_obj_center(lbl_volume_value);
    
    // Initial value
    char buf[4];
    snprintf(buf, sizeof(buf), "%d", current_volume);
    lv_label_set_text(lbl_volume_value, buf);
}

void create_radio_list() {
    screen_radio_list = lv_obj_create(NULL);
    lv_obj_t *list = lv_list_create(screen_radio_list);
    lv_obj_set_size(list, LCD_H_RES, LCD_V_RES);
    lv_obj_center(list);

    group_radio_list = lv_group_create();

    lv_obj_t *btn;
    for (int i = 0; i < station_count; i++) {
        btn = lv_list_add_btn(list, NULL, stations[i].title);
        lv_obj_add_event_cb(btn, radio_list_event_handler, LV_EVENT_CLICKED, NULL);
        lv_obj_set_style_bg_color(btn, lv_color_hex(0xFF0000), LV_STATE_FOCUSED);
        lv_obj_set_style_text_color(btn, lv_color_hex(0xFFFFFF), LV_STATE_FOCUSED);
        lv_group_add_obj(group_radio_list, btn);
    }
    btn = lv_list_add_btn(list, NULL, "Back");
    lv_obj_add_event_cb(btn, radio_list_event_handler, LV_EVENT_CLICKED, NULL);
    lv_obj_set_style_bg_color(btn, lv_color_hex(0xFF0000), LV_STATE_FOCUSED);
    lv_obj_set_style_text_color(btn, lv_color_hex(0xFFFFFF), LV_STATE_FOCUSED);
    lv_group_add_obj(group_radio_list, btn);
}

void create_now_playing_screen() {
    screen_now_playing = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(screen_now_playing, lv_color_hex(0x000000), 0);
    lv_obj_add_event_cb(screen_now_playing, now_playing_event_handler, LV_EVENT_CLICKED, NULL);

    lbl_np_station_num = lv_label_create(screen_now_playing);
    lv_obj_set_style_text_color(lbl_np_station_num, lv_color_hex(0x00FF00), 0);
    lv_obj_align(lbl_np_station_num, LV_ALIGN_TOP_LEFT, 10, 10);

    lbl_np_station_name = lv_label_create(screen_now_playing);
    lv_obj_set_style_text_color(lbl_np_station_name, lv_color_hex(0x00FF00), 0);
    lv_obj_set_width(lbl_np_station_name, LCD_H_RES - 20);
    lv_label_set_long_mode(lbl_np_station_name, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_align(lbl_np_station_name, LV_ALIGN_TOP_LEFT, 10, 35);

    lbl_np_genre = lv_label_create(screen_now_playing);
    lv_obj_set_style_text_color(lbl_np_genre, lv_color_hex(0x00FF00), 0);
    lv_obj_set_width(lbl_np_genre, LCD_H_RES - 20);
    lv_label_set_long_mode(lbl_np_genre, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_align(lbl_np_genre, LV_ALIGN_TOP_LEFT, 10, 60);

    lbl_np_song_info = lv_label_create(screen_now_playing);
    lv_obj_set_style_text_color(lbl_np_song_info, lv_color_hex(0x00FFFF), 0);
    lv_obj_set_width(lbl_np_song_info, LCD_H_RES - 20);
    lv_label_set_long_mode(lbl_np_song_info, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_align(lbl_np_song_info, LV_ALIGN_TOP_LEFT, 10, 85);

    lbl_np_ip = lv_label_create(screen_now_playing);
    lv_obj_set_style_text_color(lbl_np_ip, lv_color_hex(0x00FF00), 0);
    lv_obj_align(lbl_np_ip, LV_ALIGN_BOTTOM_LEFT, 10, -35);

    lbl_np_volume = lv_label_create(screen_now_playing);
    lv_obj_set_style_text_color(lbl_np_volume, lv_color_hex(0x00FF00), 0);
    lv_obj_align(lbl_np_volume, LV_ALIGN_BOTTOM_LEFT, 10, -10);
    
    lv_obj_t* back_label = lv_label_create(screen_now_playing);
    lv_obj_set_style_text_color(back_label, lv_color_hex(0xFF0000), 0);
    lv_label_set_text(back_label, "Press to go back");
    lv_obj_align(back_label, LV_ALIGN_BOTTOM_MID, 0, -60);
}

void create_settings_menu() {
    screen_settings = lv_obj_create(NULL);
    lv_obj_t *list = lv_list_create(screen_settings);
    lv_obj_set_size(list, LCD_H_RES, LCD_V_RES);
    lv_obj_center(list);

    group_settings = lv_group_create();

    char buf[128];
    snprintf(buf, sizeof(buf), "SSID: %s", WiFi.SSID().c_str());

    lv_obj_t *btn;
    btn = lv_list_add_btn(list, NULL, buf);
    lv_obj_add_event_cb(btn, settings_menu_event_handler, LV_EVENT_CLICKED, NULL);
    lv_obj_set_style_bg_color(btn, lv_color_hex(0xFF0000), LV_STATE_FOCUSED);
    lv_obj_set_style_text_color(btn, lv_color_hex(0xFFFFFF), LV_STATE_FOCUSED);
    lv_group_add_obj(group_settings, btn);

    btn = lv_list_add_btn(list, NULL, "Back");
    lv_obj_add_event_cb(btn, settings_menu_event_handler, LV_EVENT_CLICKED, NULL);
    lv_obj_set_style_bg_color(btn, lv_color_hex(0xFF0000), LV_STATE_FOCUSED);
    lv_obj_set_style_text_color(btn, lv_color_hex(0xFFFFFF), LV_STATE_FOCUSED);
    lv_group_add_obj(group_settings, btn);
}

void create_wifi_list() {
    // Delete old screen and group if they exist (wifi list is created on demand)
    if (screen_wifi_list) lv_obj_del(screen_wifi_list);
    if (group_wifi_list) lv_group_del(group_wifi_list);

    screen_wifi_list = lv_obj_create(NULL);
    lv_obj_t *list = lv_list_create(screen_wifi_list);
    lv_obj_set_size(list, LCD_H_RES, LCD_V_RES);
    lv_obj_center(list);

    group_wifi_list = lv_group_create();

    lv_obj_t* btn_scanning = lv_list_add_btn(list, NULL, "Scanning...");

    // This is a blocking scan, for a real app, use async scan
    int n = WiFi.scanNetworks();
    lv_obj_del(btn_scanning); // Remove "Scanning..."

    lv_obj_t *btn;
    if (n == 0) {
        lv_list_add_text(list, "No networks found");
    } else {
        for (int i = 0; i < n; ++i) {
            btn = lv_list_add_btn(list, NULL, WiFi.SSID(i).c_str());
            lv_obj_add_event_cb(btn, wifi_list_event_handler, LV_EVENT_CLICKED, NULL);
            lv_obj_set_style_bg_color(btn, lv_color_hex(0xFF0000), LV_STATE_FOCUSED);
            lv_obj_set_style_text_color(btn, lv_color_hex(0xFFFFFF), LV_STATE_FOCUSED);
            lv_group_add_obj(group_wifi_list, btn);
        }
    }
    btn = lv_list_add_btn(list, NULL, "Back");
    lv_obj_add_event_cb(btn, wifi_list_event_handler, LV_EVENT_CLICKED, NULL);
    lv_obj_set_style_bg_color(btn, lv_color_hex(0xFF0000), LV_STATE_FOCUSED);
    lv_obj_set_style_text_color(btn, lv_color_hex(0xFFFFFF), LV_STATE_FOCUSED);
    lv_group_add_obj(group_wifi_list, btn);
}


// -----------------------------------------------------------------------------
// Helpers
// -----------------------------------------------------------------------------
void set_volume(int vol) {
    if (vol < 0) current_volume = 0;
    else if (vol > 30) current_volume = 30;
    else current_volume = vol;

    // Scale 0-30 to audio library's 0-21
    int audio_lib_volume = (int)((current_volume / 30.0f) * 21.0f);
    audio.setVolume(audio_lib_volume);

    // Update UI
    char buf[16];
    if (lv_disp_get_scr_act(lv_disp_get_default()) == screen_volume) {
        snprintf(buf, sizeof(buf), "%d", current_volume);
        lv_label_set_text(lbl_volume_value, buf);
    }
    snprintf(buf, sizeof(buf), "Vol: %d", current_volume);
    if(lbl_np_volume) lv_label_set_text(lbl_np_volume, buf);

    ESP_LOGI(TAG, "Volume set to %d (Audio lib: %d)", current_volume, audio_lib_volume);
}

void play_station(int station_index) {
    if (station_index >= station_count) return;
    current_station = station_index;
    
    audio.stopSong();
    vTaskDelay(pdMS_TO_TICKS(50));
    
    is_playing = audio.connecttohost(stations[current_station].url);
    
    // Update the "Now Playing" screen
    lvgl_port_lock(0);
    char buf[32];
    snprintf(buf, sizeof(buf), "Station %d/%d", current_station + 1, station_count);
    lv_label_set_text(lbl_np_station_num, buf);
    lv_label_set_text(lbl_np_station_name, stations[current_station].title);
    lv_label_set_text(lbl_np_genre, stations[current_station].genre);
    lv_label_set_text(lbl_np_song_info, is_playing ? "Playing..." : "Connection Failed");
    lvgl_port_unlock();
}


// -----------------------------------------------------------------------------
// Core Tasks
// -----------------------------------------------------------------------------

void audio_loop_task(void *param) {
    while (1) {
        audio.loop();
        vTaskDelay(pdMS_TO_TICKS(2)); 
    }
}

// -----------------------------------------------------------------------------
// Initialisation
// -----------------------------------------------------------------------------

static void spiffs_init(void) {
    esp_vfs_spiffs_conf_t conf = { .base_path = "/spiffs", .partition_label = NULL, .max_files = 5, .format_if_mount_failed = true };
    esp_vfs_spiffs_register(&conf);
}

static void load_init_config(void) {
    FILE *f = fopen(INIT_FILE, "r");
    if (!f) {
        ESP_LOGW(TAG, "init.json not found, using default WiFi credentials");
        return;
    }

    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);

    char *json_buf = (char *)malloc(size + 1);
    if (!json_buf) {
        fclose(f);
        return;
    }

    fread(json_buf, 1, size, f);
    json_buf[size] = '\0';
    fclose(f);

    cJSON *root = cJSON_Parse(json_buf);
    free(json_buf);

    if (!root) {
        ESP_LOGE(TAG, "Failed to parse init.json");
        return;
    }

    cJSON *wifi = cJSON_GetObjectItem(root, "wifi");
    if (wifi) {
        cJSON *ssid = cJSON_GetObjectItem(wifi, "ssid");
        cJSON *password = cJSON_GetObjectItem(wifi, "password");

        if (ssid && cJSON_IsString(ssid)) {
            strncpy(wifi_ssid, ssid->valuestring, sizeof(wifi_ssid) - 1);
            ESP_LOGI(TAG, "Loaded SSID: %s", wifi_ssid);
        }
        if (password && cJSON_IsString(password)) {
            strncpy(wifi_password, password->valuestring, sizeof(wifi_password) - 1);
            ESP_LOGI(TAG, "Loaded WiFi password");
        }
    }

    cJSON_Delete(root);
}

static void save_init_config(const char *ssid, const char *password) {
    cJSON *root = cJSON_CreateObject();
    cJSON *wifi = cJSON_CreateObject();

    cJSON_AddStringToObject(wifi, "ssid", ssid);
    cJSON_AddStringToObject(wifi, "password", password);
    cJSON_AddItemToObject(root, "wifi", wifi);

    char *json_str = cJSON_Print(root);
    cJSON_Delete(root);

    if (!json_str) {
        ESP_LOGE(TAG, "Failed to create JSON string");
        return;
    }

    FILE *f = fopen(INIT_FILE, "w");
    if (!f) {
        ESP_LOGE(TAG, "Failed to open init.json for writing");
        free(json_str);
        return;
    }

    fprintf(f, "%s", json_str);
    fclose(f);
    free(json_str);

    // Update current credentials
    strncpy(wifi_ssid, ssid, sizeof(wifi_ssid) - 1);
    strncpy(wifi_password, password, sizeof(wifi_password) - 1);

    ESP_LOGI(TAG, "Saved WiFi config: SSID=%s", ssid);
}

static int load_stations(void) {
    FILE *f = fopen(STATIONS_FILE, "r");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *json_buf = (char *)malloc(size + 1);
    if (!json_buf) { fclose(f); return 0; }
    fread(json_buf, 1, size, f);
    json_buf[size] = '\0';
    fclose(f);

    cJSON *root = cJSON_Parse(json_buf);
    free(json_buf);
    if (!root) return 0;
    cJSON *streams = cJSON_GetObjectItem(root, "streams");
    if (streams && cJSON_IsArray(streams)) {
        station_count = 0;
        cJSON *stream;
        cJSON_ArrayForEach(stream, streams) {
            if (station_count >= MAX_STATIONS) break;
            cJSON *title = cJSON_GetObjectItem(stream, "title");
            cJSON *genre = cJSON_GetObjectItem(stream, "genre");
            cJSON *url = cJSON_GetObjectItem(stream, "url");
            if (title && url) {
                strncpy(stations[station_count].title, title->valuestring, sizeof(stations[0].title)-1);
                if(genre) strncpy(stations[station_count].genre, genre->valuestring, sizeof(stations[0].genre)-1);
                strncpy(stations[station_count].url, url->valuestring, sizeof(stations[0].url)-1);
                station_count++;
            }
        }
    }
    cJSON_Delete(root);
    ESP_LOGI(TAG, "Loaded %d stations", station_count);
    return station_count;
}

static void display_init(void) {
    gpio_config_t bk_gpio_config = {};
    bk_gpio_config.pin_bit_mask = 1ULL << PIN_NUM_BL;
    bk_gpio_config.mode = GPIO_MODE_OUTPUT;
    bk_gpio_config.pull_up_en = GPIO_PULLUP_DISABLE;
    bk_gpio_config.pull_down_en = GPIO_PULLDOWN_DISABLE;
    bk_gpio_config.intr_type = GPIO_INTR_DISABLE;
    ESP_ERROR_CHECK(gpio_config(&bk_gpio_config));
    gpio_set_level((gpio_num_t)PIN_NUM_BL, 1);

    spi_bus_config_t bus_cfg = {};
    bus_cfg.mosi_io_num = PIN_NUM_MOSI;
    bus_cfg.sclk_io_num = PIN_NUM_CLK;
    bus_cfg.max_transfer_sz = LCD_H_RES * 80 * sizeof(uint16_t);
    ESP_ERROR_CHECK(spi_bus_initialize(LCD_HOST, &bus_cfg, SPI_DMA_CH_AUTO));

    esp_lcd_panel_io_handle_t io_handle = NULL;
    esp_lcd_panel_io_spi_config_t io_config = {};
    io_config.cs_gpio_num = PIN_NUM_CS;
    io_config.dc_gpio_num = PIN_NUM_DC;
    io_config.spi_mode = 0;
    io_config.pclk_hz = LCD_SPI_FREQ_HZ;
    io_config.trans_queue_depth = 10;
    io_config.lcd_cmd_bits = 8;
    io_config.lcd_param_bits = 8;
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)LCD_HOST, &io_config, &io_handle));
    
    esp_lcd_panel_dev_config_t panel_config = {};
    panel_config.reset_gpio_num = PIN_NUM_RST;
    panel_config.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_BGR;
    panel_config.bits_per_pixel = 16;
    ESP_ERROR_CHECK(esp_lcd_new_panel_ili9341(io_handle, &panel_config, &panel_handle));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(panel_handle));
    ESP_ERROR_CHECK(esp_lcd_panel_init(panel_handle));
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel_handle, true));

    const lvgl_port_cfg_t lvgl_cfg = ESP_LVGL_PORT_INIT_CONFIG();
    ESP_ERROR_CHECK(lvgl_port_init(&lvgl_cfg));
    const lvgl_port_display_cfg_t disp_cfg = {
        .io_handle = io_handle, .panel_handle = panel_handle, .buffer_size = LCD_H_RES * 40, .double_buffer = true,
        .hres = LCD_V_RES, .vres = LCD_H_RES, .monochrome = false,
        .rotation = { .swap_xy = true, .mirror_x = false, .mirror_y = false },
        .flags = { .buff_dma = true }
    };
    lvgl_disp = lvgl_port_add_disp(&disp_cfg);
    lv_disp_set_rotation(lvgl_disp, LV_DISP_ROT_270);
    lvgl_mutex = (SemaphoreHandle_t)1;
}

static void encoder_init() {
    encoder_event_queue = xQueueCreate(10, sizeof(encoder_event_t));
    
    gpio_config_t io_conf = {};
    io_conf.pin_bit_mask = (1ULL << ROTARY_ENCODER_CLK_GPIO);
    io_conf.mode = GPIO_MODE_INPUT;
    io_conf.pull_up_en = GPIO_PULLUP_ENABLE;
    io_conf.pull_down_en = GPIO_PULLDOWN_DISABLE;
    io_conf.intr_type = GPIO_INTR_NEGEDGE;  // Only trigger on falling edge
    gpio_config(&io_conf);
    
    io_conf.pin_bit_mask = (1ULL << ROTARY_ENCODER_SW_GPIO);
    io_conf.intr_type = GPIO_INTR_NEGEDGE;
    gpio_config(&io_conf);

    io_conf.pin_bit_mask = (1ULL << ROTARY_ENCODER_DT_GPIO);
    io_conf.intr_type = GPIO_INTR_DISABLE;
    gpio_config(&io_conf);

    gpio_install_isr_service(0);
    gpio_isr_handler_add(ROTARY_ENCODER_CLK_GPIO, rotary_isr_handler, NULL);
    gpio_isr_handler_add(ROTARY_ENCODER_SW_GPIO, switch_isr_handler, NULL);

    xTaskCreate(encoder_task, "encoder_task", 8192, NULL, 10, NULL);
    ESP_LOGI(TAG, "Encoder init complete");
}


// -----------------------------------------------------------------------------
// App Main
// -----------------------------------------------------------------------------
extern "C" void app_main() {
    initArduino();

    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);
    
    spiffs_init();
    load_init_config();
    load_stations();

    display_init();
    encoder_init();

    lvgl_port_lock(0);

    // Create all UI screens (each creates its own group)
    create_main_menu();
    create_control_menu();
    create_volume_screen();
    create_radio_list();
    create_now_playing_screen();
    create_settings_menu();
    // screen_wifi_list is created on demand

    // Set initial active group and load main menu
    g_group = group_main_menu;
    lv_scr_load(screen_main_menu);
    // First button is already focused when added to group
    lvgl_port_unlock();

    WiFi.mode(WIFI_STA);
    WiFi.begin(wifi_ssid, wifi_password);
    
    int retry = 0;
    while (WiFi.status() != WL_CONNECTED && retry < 20) {
        vTaskDelay(pdMS_TO_TICKS(500));
        retry++;
    }

    // Update IP label on "Now Playing" screen
    lvgl_port_lock(0);
    if (WiFi.status() == WL_CONNECTED) {
        char ip_buf[64];
        snprintf(ip_buf, sizeof(ip_buf), "IP: %s", WiFi.localIP().toString().c_str());
        if(lbl_np_ip) lv_label_set_text(lbl_np_ip, ip_buf);
    } else {
        if(lbl_np_ip) lv_label_set_text(lbl_np_ip, "IP: ---");
    }
    lvgl_port_unlock();

    // Setup Audio
    audio.setPinout(I2S_BCLK, I2S_LRC, I2S_DOUT);
    set_volume(current_volume);
    
    // Start background tasks
    xTaskCreatePinnedToCore(audio_loop_task, "audio_loop", 10240, NULL, 5, NULL, 1);

    ESP_LOGI(TAG, "Initialization complete. Entering main loop.");
}
