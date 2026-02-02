# Project: ESP32-S3 Internet Radio (ILI9341 + LVGL)

## Overview
This project is an internet radio player for the ESP32-S3, featuring an ILI9341 TFT display with an LVGL-based user interface. It streams MP3 stations, decodes them using the Helix MP3 decoder, and outputs audio via I2S.

**Key Features:**
*   **Audio:** Real-time MP3 streaming and decoding (Helix lib).
*   **UI:** LVGL 8.x interface on ILI9341 (SPI) displaying station info and metadata.
*   **Connectivity:** WiFi station mode.
*   **Storage:** SPIFFS filesystem for storing the station list (`radiolist.json`).
*   **Control:** Physical button (GPIO 0) to cycle stations.
*   **Management:** Embedded web server to upload/update the station list.

## Architecture

### Hardware Configuration
*   **Microcontroller:** ESP32-S3
*   **Display:** ILI9341 (SPI Interface)
    *   MOSI: GPIO 11
    *   CLK: GPIO 12
    *   CS: GPIO 10
    *   DC: GPIO 8
    *   RST: GPIO 9
    *   BL: GPIO 21
*   **Audio (I2S):**
    *   BCK: GPIO 7
    *   WS: GPIO 5
    *   DO: GPIO 6
*   **Input:** Button on GPIO 0

### Software Components
*   **`main/main.c`:** Application entry point. Handles initialization, WiFi connection, and creates the following FreeRTOS tasks:
    *   `audio_stream_task`: Fetches MP3 data from the URL and handles ICY metadata.
    *   `audio_decode_task`: Decodes MP3 frames to PCM and writes to I2S.
*   **LVGL UI:** Draws station name, genre, and IP address.
*   **SPIFFS:** Stores `radiolist.json` containing station URLs.

## Building and Running

This project uses the Espressif IoT Development Framework (ESP-IDF).

### Prerequisites
*   ESP-IDF v5.0 or later.
*   ESP32-S3 target configured (`idf.py set-target esp32s3`).

### Key Commands

1.  **Build:**
    ```bash
    idf.py build
    ```

2.  **Flash (App + Bootloader + Partition Table):**
    ```bash
    idf.py flash
    ```

3.  **Monitor Output:**
    ```bash
    idf.py monitor
    ```

4.  **Flash SPIFFS Data (Station List):**
    This project uses a custom partition table with a SPIFFS partition. The `radiolist.json` file in `spiffs_data/` needs to be flashed.
    *(Note: Check if `spiffs_create_partition_image` is configured in `CMakeLists.txt`. If not, you might need to flash it manually or via the web interface).*

## Development Conventions
*   **Style:** Standard C (C99/C11).
*   **Logging:** Uses `ESP_LOGx` macros (Tag: "RADIO").
*   **Dependencies:** Managed via `idf_component.yml` (includes `lvgl`, `esp_lcd_ili9341`, `esp-libhelix-mp3`).
*   **Concurrency:** Uses FreeRTOS primitives (Semaphores, EventGroups, RingBuffers) for task synchronization and data passing.

## Configuration
*   **WiFi Credentials:** Currently hardcoded in `main.c` (`WIFI_SSID`, `WIFI_PASSWORD`).
*   **Station List:** Managed via `spiffs_data/radiolist.json`. The web interface allows updating this list at runtime.
