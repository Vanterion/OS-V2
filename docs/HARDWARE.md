# Hardware — ESP32-2432S028R CYD

## Confirmed project target

- Board: ESP32-2432S028R (Cheap Yellow Display / CYD)
- MCU: ESP32-WROOM-32 family
- Display: 2.8-inch 240x320 TFT, commonly ILI9341
- Touch: resistive XPT2046, commonly sharing the display SPI bus
- Wi-Fi: onboard ESP32
- Cloud media storage: Cloudflare R2

## Common CYD pin map used by the firmware

| Signal | GPIO |
|---|---:|
| TFT SCLK | 14 |
| TFT MISO | 12 |
| TFT MOSI | 13 |
| TFT CS | 15 |
| TFT DC | 2 |
| TFT RESET | tied to board reset / -1 |
| TFT backlight | 21 |
| Touch CS | 33 |
| Touch IRQ | 36 (not required by current polling implementation) |

These are common ESP32-2432S028R CYD assignments, not a guarantee for every board revision or clone. Confirm silkscreen and board revision before attaching external hardware. GPIO 12 is a boot-strapping pin; avoid adding external circuitry that forces an unsuitable level during boot.

## Firmware display stack

- TFT_eSPI drives the ILI9341 display.
- TFT_eSPI touch support reads the XPT2046 using TOUCH_CS.
- Touch calibration is performed once and stored in ESP32 Preferences (NVS).
- The current UI is landscape 320x240.

## Important constraints

- The standard ESP32-WROOM-32 has no PSRAM. Do not allocate a full-screen RGB565 framebuffer (about 150 KiB).
- Current Stage 03 firmware implements the home screen, Cloud Gallery metadata list, touch selection, and cloud wallpaper-key selection.
- Actual JPEG/PNG/WebP decoding and drawing on the TFT is not yet implemented. Start with baseline JPEG and a streaming/strip decoder; do not download entire large images into RAM.
- Cloud API currently uses a prototype bearer token. A token embedded in firmware can be extracted. Replace it with per-device, revocable, short-lived credentials before public deployment.
- TLS certificate verification must replace the prototype's insecure TLS setting before production.

## External modules

The CYD has limited exposed GPIO. Do not assign speaker, SD, or other peripherals until the exact board revision and occupied pins are checked.
