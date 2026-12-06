# VANTERION VISION — Bring-up Checklist

This checklist separates what CI can prove from what requires the physical CYD board.

## 1. Build verification

- [ ] Open the latest [Firmware Build workflow](https://github.com/Vanterion/OS-V2/actions/workflows/firmware-build.yml).
- [ ] Confirm the run for the current `main` commit is green.
- [ ] Download the `VANTERION-VISION-CYD-firmware` artifact.
- [ ] Keep the artifact with its commit SHA so the flashed firmware can be traced to source.
- [ ] A successful CI build is not proof that the display, touch, SD card, Wi-Fi, or cloud service works on the physical board.

## 2. Prepare the board and SD card

- Confirm the board is the ESP32-2432S028R CYD and check the TFT controller marking/revision.
- Use a known-good microSD card formatted as FAT32. Back up files before formatting.
- Firmware currently performs an SD mount and read/write verification; it does **not** format the card automatically.
- Do not connect external hardware to GPIO pins until the board revision and pin map have been checked.
- Use a stable USB power source during first boot.

## 3. Local firmware configuration

1. Copy `firmware/src/secrets.example.h` to `firmware/src/secrets.h`.
2. Fill in the Wi-Fi SSID, Wi-Fi password, Worker API URL, and device token.
3. Keep `secrets.h` private; it is ignored by Git.
4. Verify the Worker has an R2 binding named `MEDIA_BUCKET` and a secret named `DEVICE_API_TOKEN`.

## 4. First physical boot

Observe the TFT and Serial Monitor at 115200 baud.

Expected diagnostic sequence includes:
- `SD: initializing SPI bus`
- SD card type/capacity
- `SD: write test passed`
- `SD: read/verify passed`
- `SD: READY (filesystem mounted)`

If SD fails, the device should continue booting and report that the SD cache is unavailable. Do not assume image viewing will work until the SD test passes.

## 5. Touchscreen calibration

Touch limits in firmware are approximate defaults, not calibrated values for every CYD batch.

- Check all four screen corners and the center.
- If taps are offset or axes are reversed, record the raw X/Y readings and adjust the calibration constants in `firmware/src/main.cpp`.
- Test every Home and Gallery button after calibration.
- Do not treat touch calibration as verified until it has been tested on the actual panel.

## 6. Cloud and JPEG checks

- Confirm the device joins Wi-Fi and the Worker health endpoint responds.
- Upload a small baseline JPEG to the R2-backed manager.
- Confirm the Gallery lists the image.
- Preview it on the device and verify it is cached as `/vision.tmp` on the SD card.
- Select it as wallpaper, reboot, and confirm the wallpaper key is loaded again.
- Try a progressive JPEG and confirm the firmware reports that it is unsupported.
- Current firmware limits: JPEG only, baseline encoding, maximum 4 MiB. PNG/WebP and video playback are not implemented.

## 7. Known production blockers

- Replace prototype `setInsecure()` TLS with certificate validation.
- Restrict Worker CORS to the actual web-manager origin.
- Replace the shared bearer token with revocable per-device credentials; a token compiled into firmware can be extracted.
- Test long-running Wi-Fi reconnect, repeated SD mount/unmount, heap fragmentation, and repeated image downloads.
- Verify touch calibration and display-controller compatibility across the exact hardware revision.
- FAT32 auto-format on first boot is not implemented. Do not add automatic destructive formatting without a reliable format implementation and an explicit, recoverable first-boot state.
