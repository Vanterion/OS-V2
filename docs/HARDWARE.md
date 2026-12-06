# Hardware — Stage 01

## Selected target

- Main module: ESP32-WROOM-32 (confirm exact DevKit and flash size)
- Display: 2.8-inch TFT, 320x240, touchscreen
- Audio: I2S amplifier + internal speaker
- Wireless: Wi-Fi + Bluetooth (Classic/BLE support depends on exact ESP32 variant and SDK configuration)
- Storage: Cloudflare R2; no SD card

## Must confirm before wiring

1. TFT controller (ILI9341 or other)
2. Touch controller (XPT2046 or other)
3. SPI pins and chip-select / data-command / reset pins
4. I2S BCLK, LRCLK, DATA pins
5. Amplifier model and speaker impedance/power
6. Exact WROOM board and available GPIOs

Do not assume the CYD pinout applies to a separate WROOM DevKit.

## Display memory

Use LVGL partial rendering or a direct strip renderer. Avoid allocating a full 320x240 RGB565 framebuffer (153,600 bytes) because that consumes a large fraction of available internal RAM.

## Audio

Use I2S DMA for the internal speaker. MP3 decoding will be integrated only after confirming the decoder library's memory footprint and testing heap headroom. Bluetooth A2DP output is a separate milestone and may reduce available resources.

## Video expectation

Direct MP4/H.264 decoding is out of scope for the standard WROOM-32. MP4 is accepted into cloud storage, then must be converted off-device to a constrained format. The achievable resolution and frame rate will be determined by hardware tests.
