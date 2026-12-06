# Hardware — ESP32-2432S028R CYD

## Confirmed project target

- Board: ESP32-2432S028R (Cheap Yellow Display / CYD)
- MCU: ESP32-WROOM-32 family
- Display: 2.8-inch 240x320 TFT, commonly ILI9341; some board revisions/clones may use a different controller
- Touch: resistive XPT2046 on a dedicated SPI pin set
- Wi-Fi: onboard ESP32
- Cloud media storage: Cloudflare R2

## Common CYD pin map used by the firmware

### TFT display (HSPI)

| Signal | GPIO |
|---|---:|
| TFT SCLK | 14 |
| TFT MISO | 12 |
| TFT MOSI | 13 |
| TFT CS | 15 |
| TFT DC | 2 |
| TFT RESET | -1 (board reset) |
| TFT backlight | 21 |

### XPT2046 touch (separate VSPI)

| Signal | GPIO |
|---|---:|
| Touch SCLK | 25 |
| Touch MISO | 39 |
| Touch MOSI | 32 |
| Touch CS | 33 |
| Touch IRQ | 36 |

The touch controller does **not** share the TFT SPI pins on this CYD layout. Firmware initializes a separate VSPI instance for touch. Touch raw limits currently use approximate defaults (200–3850); tune them after testing on the actual panel if taps are offset.

These are common ESP32-2432S028R assignments, not a guarantee for every board revision or clone. Some later batches use a different TFT controller (for example ST7789), so verify the display controller if the screen stays white or colours are wrong. GPIO 12 is a boot-strapping pin; avoid external circuitry that forces an unsuitable level during boot.

## Firmware display stack

- TFT_eSPI drives the ILI9341-family display.
- XPT2046_Touchscreen reads the touch panel over dedicated VSPI pins.
- The current UI is landscape 320x240.
- Wi-Fi connects using local values in `firmware/src/secrets.h`; copy `firmware/src/secrets.example.h` to that filename and fill in local settings. The real secrets file is ignored by Git.

## Important constraints

- The standard ESP32-WROOM-32 has no PSRAM. Do not allocate a full-screen RGB565 framebuffer (about 150 KiB).
- Current Stage 03 firmware implements the home screen, Cloud Gallery metadata list, touch selection, and saving the selected wallpaper key through the Cloud API.
- Actual JPEG/PNG/WebP decoding and drawing on the TFT is not yet implemented. Start with baseline JPEG and a streaming/strip decoder; do not download entire large images into RAM.
- Cloud API currently uses a prototype bearer token. A token embedded in firmware can be extracted. Replace it with per-device, revocable, short-lived credentials before public deployment.
- TLS certificate verification must replace the prototype's insecure TLS setting before production.

## External modules

The CYD has limited exposed GPIO. The board also has an SD slot and audio-related circuitry on some revisions, but do not assign external peripherals until the exact board revision and occupied pins are checked.
