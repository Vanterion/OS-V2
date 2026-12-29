# VANTERION OS Web Settings — Cloudflare Access and Device API

## Current stage

The responsive Settings interface is available at `/settings.html` in the Web Manager. This PR does not implement or verify Cloudflare Access. Configure an Access application for every public hostname, verify the policy with an unauthenticated browser, and keep the controls disabled until the API and firmware command handlers are implemented and tested.

## Stage 02 — control-plane foundation

A D1 database named `vanterion-os-control-db` exists in one connected Cloudflare account, but the GitHub Vanterion deployment account is different and the database currently has zero tables. Confirm the intended Cloudflare account before binding it. The schema is versioned in `cloud/migrations/0001_os_control.sql`; it has not been applied.

After the migration is applied to the confirmed non-production database, it will contain:

- `device_status`: latest device name, online state, Wi-Fi/IP, firmware version, brightness, volume, mute state, and last-seen timestamp.
- `device_commands`: short-lived, allow-listed commands with pending/claimed/acknowledged/expired/failed states.

The existing Cloudflare R2 bucket remains the media-file store. D1 is only for device state and the command mailbox; media files are not copied into D1.

## Protect the Settings page and API

Before exposing the Web Manager, configure a self-hosted Cloudflare Zero Trust Access application for every hostname, including workers.dev if enabled. Keep the Allow policy restricted to the intended owner identity. Do not use a broad Everyone policy. This configuration is not verified by this PR.

The Web Manager Worker must validate the `Cf-Access-Jwt-Assertion` JWT (signature using the Access team JWKS, issuer, audience, and expiry) on every browser Settings API request. Do not trust an email header supplied by the browser.

The ESP32 must authenticate separately using its device credential. Never place `DEVICE_API_TOKEN` in browser JavaScript. Do not pass the browser's Access identity token to the device.

## Device communication design

The ESP32 is normally behind a home Wi-Fi router, so the browser cannot directly reach it from the public internet. Use a server-side command mailbox:

1. The Access-protected web page sends a validated settings command to the Web Manager API.
2. The API validates the Access JWT and allow-listed command/value, then stores a short-lived command in D1.
3. The ESP32 polls the API over its outbound HTTPS connection using its device credential.
4. The ESP32 applies the supported setting and acknowledges the command.
5. The page reads the acknowledged device state from the API.

Commands must expire, be scoped to the registered device, and be acknowledged before the UI reports success. Add rate limits and audit-safe error handling before enabling write operations.

## Media Library

The existing R2-backed Cloud API remains responsible for file storage, gallery listing, media metadata, file delivery, and wallpaper selection. The Web Manager should call it through a server-side authenticated route or a same-origin proxy. Do not expose the device bearer token in browser code.

## Initial Settings scope

- System: device name
- Display: brightness and wallpaper selection
- Audio: volume and mute
- Network: connection status and IP address
- Device: firmware version and last-seen time

The current CYD firmware already has local media, gallery, wallpaper, and audio-related code, but remote control transport is not implemented. Do not show a control as functional until its API and firmware handler are implemented and tested on the actual ESP32-2432S028R board.

## Implementation order

1. Bind the dedicated D1 database to the API Worker.
2. Implement Access JWT verification for browser routes and device-token authentication for device routes.
3. Implement D1 status and command mailbox endpoints.
4. Add ESP32 HTTPS polling, command validation, state reporting, and acknowledgements.
5. Connect the Settings UI and R2 Media Library through the authenticated Web Manager.
6. Build firmware in CI and test each control on the physical board before enabling it.
