# ILI9341 Internet Radio (ESP32-S3)

ESP-IDF project for an ESP32-S3 based internet radio with an ILI9341 SPI TFT.
It combines LVGL UI, rotary-encoder navigation, Wi-Fi station streaming, and I2S audio output.

## Project scope

This project targets a self-contained, encoder-driven internet radio device:

- Bring up an ILI9341 display over SPI using ESP-IDF's `esp_lcd_ili9341` driver.
- Render UI screens with LVGL (menu navigation, station list, now-playing, volume).
- Connect to Wi-Fi and stream internet radio URLs.
- Output audio over I2S to an external DAC or amplifier.
- Store Wi-Fi credentials and station lists on SPIFFS.

## Key functionality

- **UI screens**: Main menu, control menu (volume), station list, now playing, settings, Wi-Fi scan list.
- **Rotary encoder input**: Up/down to navigate or change volume, press to select/back.
- **Station streaming**: Reads `spiffs_data/radiolist.json`, supports up to 50 stations.
- **Now playing**: Displays station info and stream metadata when available.
- **Wi-Fi management**: Loads credentials from `spiffs_data/init.json`, scan/select SSID in UI.
- **SPIFFS data**: Stations and Wi-Fi config stored in flash and loaded at boot.

## Hardware overview

- **MCU**: ESP32-S3
- **Display**: ILI9341 (SPI, 320x240)
- **Input**: Rotary encoder with push switch
- **Audio**: I2S output to DAC/amp

### Pin mapping (default)

Display (SPI):
- MOSI: GPIO 11
- SCLK: GPIO 12
- CS: GPIO 10
- DC: GPIO 8
- RST: GPIO 9
- BL: GPIO 21

I2S:
- DOUT: GPIO 6
- BCLK: GPIO 7
- LRC: GPIO 5

Rotary encoder:
- DT: GPIO 17
- CLK: GPIO 18
- SW: GPIO 14

Adjust these constants in `main/main.cpp` if your wiring differs.

## Software stack and dependencies

- ESP-IDF (>= 5.1)
- Arduino-ESP32 component (used for Wi-Fi convenience and Arduino core init)
- LVGL 8.4 + `esp_lvgl_port`
- `esp_lcd_ili9341` display driver
- Audio library in `components/audio` + Helix MP3 decoder

See `main/idf_component.yml` for versions.

## Project structure

- `main/main.cpp`: application logic, UI, Wi-Fi, audio, encoder handling.
- `spiffs_data/init.json`: Wi-Fi credentials.
- `spiffs_data/radiolist.json`: station list (title/genre/url).
- `components/audio`: audio playback library (vendored).
- `sdkconfig*`: project configuration.

## Configuration

### Wi-Fi

Edit `spiffs_data/init.json`:

```json
{
  "wifi": {
    "ssid": "YourSSID",
    "password": "YourPassword"
  }
}
```

The UI can scan SSIDs and save a new SSID to `init.json`. The password remains whatever is stored in the file.

### Stations

Edit `spiffs_data/radiolist.json`:

```json
{
  "streams": [
    {
      "title": "Station Name",
      "genre": "Genre",
      "url": "https://example.com/stream"
    }
  ]
}
```

Up to 50 stations are loaded on boot.

## Build and flash

```bash
idf.py set-target esp32s3
idf.py build
idf.py -p /dev/ttyUSB0 flash monitor
```

SPIFFS is bundled via `spiffs_create_partition_image(... FLASH_IN_PROJECT)` and is flashed as part of the standard `flash` target.

## Usage

- **Main menu**: Control / Radio / Settings
- **Control**: Volume screen (encoder up/down changes volume)
- **Radio**: Select a station to start streaming and open Now Playing
- **Now Playing**: Up/down adjusts volume, press stops and returns to menu
- **Settings**: View current SSID and scan for networks

## Notes and limitations

- Wi-Fi scanning is synchronous (UI blocks while scanning).
- Volume UI range is 0-30 and is mapped to the audio library's 0-21 range.
- Display rotation is set for a 320x240 panel with LVGL rotation.

