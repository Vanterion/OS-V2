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

### XPT2046 touch and microSD cache (same VSPI peripheral, different GPIO pin sets)

| Signal | GPIO |
|---|---:|
| Touch SCLK | 25 |
| Touch MISO | 39 |
| Touch MOSI | 32 |
| Touch CS | 33 |
| Touch IRQ | 36 |

| microSD SCLK | 18 |
| microSD MISO | 19 |
| microSD MOSI | 23 |
| microSD CS | 5 |

The touch controller does **not** share the TFT SPI pins on this CYD layout. Firmware initializes a separate VSPI instance for touch. Touch raw limits currently use approximate defaults (200–3850); tune them after testing on the actual panel if taps are offset.

These are common ESP32-2432S028R assignments, not a guarantee for every board revision or clone. Some later batches use a different TFT controller (for example ST7789), so verify the display controller if the screen stays white or colours are wrong. GPIO 12 is a boot-strapping pin; avoid external circuitry that forces an unsuitable level during boot.

## Firmware display stack

- TFT_eSPI drives the ILI9341-family display.
- XPT2046_Touchscreen reads the touch panel over dedicated VSPI pins.
- The current UI is landscape 320x240.
- Wi-Fi connects using local values in `firmware/src/secrets.h`; copy `firmware/src/secrets.example.h` to that filename and fill in local settings. The real secrets file is ignored by Git.

## Important constraints

- The standard ESP32-WROOM-32 has no PSRAM. Do not allocate a full-screen RGB565 framebuffer (about 150 KiB).
- Current Stage 04 firmware implements the home screen, Cloud Gallery metadata list, touch selection, and saving the selected wallpaper key through the Cloud API.
- Stage 04 adds baseline JPEG decoding with JPEGDEC and draws small MCU blocks directly to TFT_eSPI; no full-screen framebuffer or full-image RAM buffer is allocated.
- To keep heap use low, the image is streamed from the Worker to a temporary `/vision.tmp` file on the CYD microSD slot in 512-byte chunks, then decoded from the card. A microSD card formatted FAT32 is therefore required for image viewing. Firmware currently checks card mount and read/write operation at boot; it does **not** format the card. Format it as FAT32 on a computer before use and back up its contents first. The same VSPI bus is reconfigured between the XPT2046 touch controller and microSD; touch is inactive while the card is being read.
- Current image constraints: JPEG only, baseline (not progressive), maximum 4 MiB per image. PNG/WebP are still listed by the web manager but are not rendered by the ESP32 firmware yet.
- JPEGDEC documents a decoder footprint below about 22 KiB; firmware limits output blocks to 512 pixels to reduce the default pixel buffer. Actual heap use and stability still require a physical-board test.
- Cloud API currently uses a prototype bearer token. A token embedded in firmware can be extracted. Replace it with per-device, revocable, short-lived credentials before public deployment.
- TLS certificate verification must replace the prototype's insecure TLS setting before production.

## External modules

The CYD has limited exposed GPIO. The board also has an SD slot and audio-related circuitry on some revisions, but do not assign external peripherals until the exact board revision and occupied pins are checked.


## Stage 05 — Media Center library

- The Media Center lists MP3 and MJPEG media from Cloudflare R2 through the authenticated Worker API.
- The device can cache selected cloud media to `/media/music` or `/media/videos` on SD (25 MiB per file).
- If the cloud library cannot be reached, the device falls back to scanning those SD cache folders and can show already-cached media offline.
- The SD card is a device cache/offline library, not the primary upload workflow. Uploads are made through the Web Manager to Cloudflare R2.
- MP3 decoding/audio playback and MJPEG frame playback are not implemented yet.
- No GPIO assignments were changed for audio. Keep the known-working speaker connection unchanged while the playback backend and exact audio interface are verified.

## Hybrid media cache

Cloudflare R2 is the primary media library. The device lists media over the authenticated `/api/media` endpoint and can cache a selected file to `/media/music` or `/media/videos` on SD. Current cache limit is 25 MiB per file. This firmware stage does not yet implement MP3 or MJPEG decoding/playback. No audio wiring or GPIO changes were made.
