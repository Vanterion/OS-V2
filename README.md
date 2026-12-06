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

## Stage 01 status

Architecture and starter scaffolding. Hardware playback is **not yet validated**. No claim of MP4/MP3 playback should be made until the corresponding decoder and hardware tests pass.

## Hardware target

- ESP32-WROOM-32
- 2.8-inch 320x240 TFT + touch (exact controller and touch controller must be confirmed)
- I2S amplifier + internal speaker
- Bluetooth audio as a separate output mode
- Cloudflare R2 for media objects; no SD card required

## Cloud setup

Create an R2 bucket and bind it to the Worker as `MEDIA_BUCKET`. Configure the Worker secret `DEVICE_API_TOKEN`; never put this token in firmware source control. See [Cloud API setup](docs/CLOUD.md).

## Build firmware

Open `firmware/platformio.ini` in PlatformIO. Confirm the exact ESP32 board, TFT controller, touch controller, speaker amplifier, and pin map before wiring or flashing. See [Hardware notes](docs/HARDWARE.md).

## License

See [LICENSE](LICENSE).
