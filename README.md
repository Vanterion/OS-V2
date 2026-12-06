# VANTERION VISION

A cloud-connected media player project for ESP32-WROOM-32 with a 2.8-inch 320x240 touchscreen, Wi-Fi, Bluetooth, and audio output.

> **Important hardware boundary:** ESP32-WROOM-32 has no video hardware decoder and no PSRAM on the standard module. This project therefore separates **file acceptance** from **on-device playback**:
>
> - The cloud library can accept arbitrary file types (subject to configured upload limits).
> - MP3 playback is a planned native capability using a streaming decoder.
> - MP4 files are accepted and stored in Cloudflare R2, but must be transcoded by a separate FFmpeg-capable service into a device-friendly stream/profile before the WROOM-32 can play them. The Worker is not an FFmpeg transcoder.
> - Unsupported file types remain downloadable/manageable, but are not claimed to be playable.

## Project layout

- `firmware/` — ESP32 firmware (PlatformIO / Arduino framework)
- `cloud/` — Cloudflare Worker API for R2-backed file storage
- `web-manager/` — phone-friendly browser file manager
- `docs/` — architecture, formats, hardware and development notes

## Current firmware status — Stage 04

The firmware targets the ESP32-2432S028R CYD and includes the TFT_eSPI UI, XPT2046 touch, Wi-Fi, Cloud Gallery, wallpaper selection, and a low-RAM baseline JPEG renderer. JPEG files are streamed to the onboard microSD slot in 512-byte chunks and decoded from the card with JPEGDEC using 512-pixel output blocks; gallery metadata is limited to 12 compact entries. A full-image RAM buffer and full-screen framebuffer are avoided. The previous firmware revision passed the GitHub Actions PlatformIO build. Later stability fixes are being rebuilt. The firmware has **not yet been tested on physical hardware**. Stage 05 adds a Media Center UI backed by a Cloudflare R2 media library, with an SD-card offline cache for selected files. MP3/MJPEG decoding and playback are still pending. PNG/WebP rendering is also not implemented.

## Hardware target

- ESP32-2432S028R CYD (ESP32-WROOM-32, 2.8-inch 320x240 TFT + XPT2046 touch)
- Common TFT controller: ILI9341; verify the exact board revision before flashing
- Onboard microSD slot for temporary JPEG cache
- Cloudflare R2 for primary media storage

MP3 and MJPEG files can now be discovered from Cloudflare R2 through the Media Center UI and selected files can be cached under `/media/music` or `/media/videos` on SD. Playback engines are not implemented yet. Bluetooth audio and PNG/WebP rendering are also not implemented.

## Cloud setup

Create an R2 bucket and bind it to the Worker as `MEDIA_BUCKET`. Configure the Worker secret `DEVICE_API_TOKEN`; never put this token in firmware source control. See [Cloud API setup](docs/CLOUD.md).

## Build firmware

Open `firmware/platformio.ini` in PlatformIO. Confirm the exact ESP32 board, TFT controller, touch controller, speaker amplifier, and pin map before wiring or flashing. See [Hardware notes](docs/HARDWARE.md).

## License

See [LICENSE](LICENSE).
