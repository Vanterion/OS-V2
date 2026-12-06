# Media ingest and playback contract

## Upload policy

The cloud library accepts arbitrary file extensions and stores the original bytes in R2. The upload API does not reject a file just because the device cannot decode it.

The device UI must distinguish:
- **Stored** — safely uploaded to the cloud library.
- **Playable** — the device has a supported playback path for this exact media profile.
- **Needs conversion** — the original is stored, but an off-device converter must create a compatible derivative.
- **Unsupported viewer** — stored/downloadable, but no device viewer is implemented.

## MP3

MP3 is the first native audio target. Firmware integration should use a small streaming MP3 decoder (evaluate Helix MP3) and feed decoded PCM to I2S using bounded DMA buffers. Do not buffer the complete MP3 file. Confirm decoder license and memory footprint before adding it as a dependency.

## MP4

MP4 is accepted and stored as an original. The standard ESP32-WROOM-32 is not expected to decode general MP4/H.264 directly.

A separate FFmpeg-capable conversion service should:
1. Inspect the source container and codecs.
2. Scale video to a tested low-resolution profile.
3. Convert video to JPEG frames (MJPEG-style sequence).
4. Convert audio to MP3 or PCM at a tested sample rate.
5. Generate a manifest containing dimensions, frame rate, duration, frame offsets/timestamps, audio format, and derivative object keys.
6. Upload derivatives and manifest to R2 while preserving the original MP4.

The Worker API is only the storage/API layer; it must not attempt CPU-heavy FFmpeg work.

## Initial target profile

The first profile is deliberately conservative: 160x120 video, low single-digit to 10 FPS, and modest audio bitrate. These are test targets, not guarantees. Increase resolution/FPS only after measurements on the actual board.

## Synchronization

Each video frame has a presentation timestamp. Audio is the master clock once audio playback is implemented. Drop late video frames rather than allowing the audio queue to underrun. Pause/rebuffer cleanly on network starvation.

## Validation checklist

- [ ] MP3 stream decode with no whole-file allocation
- [ ] MP3 output through I2S speaker
- [ ] MP4 upload preserves original file
- [ ] External converter produces manifest and derivatives
- [ ] Device reads only bounded chunks
- [ ] JPEG frame decode fits available heap
- [ ] TFT partial rendering works without full framebuffer
- [ ] Audio/video sync remains stable
- [ ] Wi-Fi + Bluetooth coexistence tested separately and together
