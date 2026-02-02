# ILI9341 (ESP32‑S3)

Minimal ESP-IDF project setup for driving an ILI9341 display on ESP32-S3.

## Quick start

```bash
idf.py set-target esp32s3
idf.py build
idf.py -p /dev/ttyUSB0 flash monitor
```

## Notes

- Configuration is in `sdkconfig` and `sdkconfig.defaults`.
- Static assets (if any) live in `spiffs_data/`.

