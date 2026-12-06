# VANTERION OS Web Settings — Cloudflare Access

## Current stage

The remote Settings interface is available at `/settings.html` in the Web Manager. This is the UI foundation only. The device status route (`GET /api/os/status`) and settings command transport are not implemented yet, so controls are intentionally disabled and the page reports that device integration is pending.

## Protect the Settings page

Create a Cloudflare Zero Trust Access application for the Web Manager hostname. Use a self-hosted application and restrict its path to the Settings interface and its assets:

- `/settings.html`
- `/settings.css`
- `/settings.js`

Create an Allow policy for the owner's exact email address only. Do not use a broad Everyone policy. Keep the existing public Cloud Library separate unless it should also be private.

## Protect the Settings API

Before enabling controls, protect the API routes with Cloudflare Access as well. The Worker must validate the `Cf-Access-Jwt-Assertion` JWT (signature using the Access team JWKS, issuer, audience, and expiry) on every browser Settings request. Do not trust an email header supplied by the browser and do not place `DEVICE_API_TOKEN` in browser JavaScript.

## Device communication design

The ESP32 is normally behind a home Wi-Fi router, so the browser cannot directly reach it from the public internet. The next implementation stage should use a server-side command mailbox:

1. The Access-protected web page sends a validated settings command to the Worker.
2. The Worker stores a short-lived command for the registered device.
3. The ESP32 polls the Worker over its outbound HTTPS connection using its device credential.
4. The ESP32 applies the supported setting and acknowledges the command.
5. The page reads the acknowledged device state.

Keep the device credential separate from the Access identity. Validate and allow-list every command and value on the Worker and firmware. Add rate limits and command expiry before exposing write operations.

## Initial Settings scope

- System: device name
- Display: brightness and wallpaper selection
- Audio: volume and mute
- Network: connection status and IP address
- Device: firmware version, last-seen time, and later a guarded restart action

Do not show a control as functional until its API and firmware handler are implemented and tested on the actual ESP32-2432S028R board.
