# Cloud API setup

## Services

- Cloudflare Worker: authenticated API and upload/download gateway.
- Cloudflare R2: private media object storage.
- Cloudflare D1: optional metadata/index database in a later milestone.
- Separate FFmpeg-capable worker/service: MP4 conversion. Do not run heavy FFmpeg transcoding inside a normal Worker request.

## R2 binding

Create a private R2 bucket and bind it to the Worker using the binding name:

`MEDIA_BUCKET`

## Worker secret

Set `DEVICE_API_TOKEN` as a Cloudflare Worker secret. Never commit the value or place it in browser JavaScript or firmware source. The current web manager asks the operator to enter the token at runtime; this is a prototype authentication flow, not a production user-login system. Do not use a privileged long-lived token on a public website.

## API starter

All API routes below require `Authorization: Bearer <DEVICE_API_TOKEN>`, except the health check.

- `GET /health` — health check.
- `GET /api/files` — list stored objects (up to 50 per request).
- `POST /api/files?name=<filename>` — upload raw request body.
- `GET /api/files/<key>` — retrieve an object; supports HTTP byte-range requests for streaming clients.
- `GET /api/media?type=audio|video&limit=16` — list MP3 or MJPEG media metadata for the device.
- `GET /api/gallery?limit=<1-100>&compact=1` — list image objects; defaults to 100. `compact=1` returns only JPEG image keys and original names. The ESP32 requests 12 compact entries to reduce JSON and heap use.
- `GET /api/wallpaper` — read the selected wallpaper key.
- `PUT /api/wallpaper` — select a stored image; JSON body: `{"key":"<object-key>"}`.

The wallpaper selection is stored in R2 at `system/wallpaper.json`. Original image files remain unchanged.

## Security and production work

CORS is restricted to one exact browser origin configured with the Worker variable `WEB_MANAGER_ORIGIN`. Set it to the full origin of the deployed manager, including scheme and any non-default port, for example `https://manager.example.com` (no trailing slash). If it is unset, browser cross-origin access is intentionally denied. Requests without an Origin header, such as the ESP32 device requests, do not need a CORS allow-origin header.

Do not treat CORS as authentication. All API routes other than `/health` still require `Authorization: Bearer <DEVICE_API_TOKEN>`. The prototype still uses one shared bearer token; before public deployment, add per-device identity and revocable/short-lived authorization, quotas, robust pagination, resumable/multipart uploads for large files, metadata persistence, and short-lived download authorization. Never expose the long-lived device secret in a public website.

## Device integration status

The browser manager can upload files, list the Cloud Gallery, preview browser-supported images, and save a selected wallpaper key. The CYD firmware can fetch and render baseline JPEG files from R2 using the SD card as a temporary cache. It does not render PNG/WebP or play audio/video yet. Firmware HTTPS requests fail closed unless `VISION_ROOT_CA_CERT` is configured in the ignored `firmware/include/secrets.h` file as a PEM root CA string. The local media control server is disabled unless `VISION_MEDIA_WEB_PASSWORD` is configured there with at least 16 characters. Its API routes require `Authorization: Bearer <password>`; the browser UI asks for the password at runtime and does not persist it. Keep this password separate from `VISION_DEVICE_TOKEN` and never commit `secrets.h`.


## Hybrid media mode

The CYD requests media metadata from `GET /api/media` and downloads a selected item from the existing authenticated file endpoint. The Worker supports byte-range responses (`206 Partial Content`) so a future streaming decoder can request portions of a file. The current firmware stage implements cloud listing and SD offline caching (up to 25 MiB per selected file); it does not yet decode or play MP3/MJPEG. Browser uploads continue to use `POST /api/files?name=<filename>` through the Web Manager.
