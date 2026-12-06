# VANTERION VISION — Architecture

## Design goals

1. Accept and store arbitrary user files in the cloud library.
2. Play MP3 audio natively where decoder and memory tests pass.
3. Accept MP4 uploads, then use an external FFmpeg-capable conversion service to create a constrained device playback asset.
4. Keep RAM bounded: streaming input, fixed buffers, no whole-file allocation, and no full-frame framebuffer.
5. Keep cloud credentials off the ESP32.

## Data path

Phone browser -> Cloudflare Worker API -> R2 object storage
                                      -> D1 metadata (planned)

ESP32 -> authenticated Worker API -> R2 byte-range/stream response
                                  -> bounded input buffer
                                  -> decoder
                                  -> partial TFT renderer / I2S audio

The Worker handles authorization, object storage, metadata, and delivery. It does not decode or transcode video.

## File acceptance vs playback

| Type | Upload/store | Device playback plan |
|---|---|---|
| MP3 | Yes | Native streaming MP3 decoder (e.g. Helix MP3), validate on target |
| MP4 | Yes | External conversion to device profile; not decoded directly by WROOM-32 |
| JPG/PNG/GIF/PDF/ZIP/other | Yes, subject to limits | Store/manage/download; playback depends on a future format-specific viewer |

Do not advertise "all formats playable". "All file types accepted" means stored and managed, not necessarily decoded by the device.

## Video strategy

The standard ESP32-WROOM-32 has limited SRAM and no dedicated H.264 decoder or PSRAM. A general-purpose MP4/H.264 player is not a realistic direct target. The initial practical path is:
- Upload original MP4 to R2.
- Transcode off-device using FFmpeg on a separate service.
- Generate a low-resolution MJPEG or JPEG-frame stream plus separately encoded audio.
- Stream frames in bounded chunks and render partial strips.
- Measure actual FPS, heap watermark, Wi-Fi stability, and A/V sync before setting supported profiles.

MJPEG is computationally simpler than H.264 but can have high bandwidth and CPU cost. The exact profile must be benchmarked on the selected TFT and WROOM board. No fixed FPS guarantee is made at architecture stage.

## Memory rules

- Never read an entire media object into RAM.
- Use fixed-size buffers and reuse them.
- Avoid dynamic String concatenation in playback hot paths.
- Keep UI animations and background scans paused or reduced during playback.
- Use partial display rendering; avoid a full 320x240 RGB565 framebuffer.
- Reserve heap for Wi-Fi/TCP, FreeRTOS, LVGL, touch, and audio drivers.
- Log free heap and minimum-ever free heap at each playback stage.
- Use DMA only with buffers allocated from memory that meets the driver requirements.

## Bluetooth and Wi-Fi

Bluetooth audio and Wi-Fi streaming compete for radio time and RAM. Initial milestone tests them separately. Concurrent Wi-Fi video streaming + Bluetooth A2DP is an optimization milestone, not a baseline promise.

## Security

- Worker secrets stay in Cloudflare secret storage.
- Device requests use per-device credentials in a later pairing milestone; do not ship one shared production token in public firmware.
- Upload names are normalized; object keys are generated server-side.
- Private R2 bucket by default; downloads require authorization or short-lived signed access.
