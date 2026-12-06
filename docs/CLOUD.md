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

Set `DEVICE_API_TOKEN` as a Cloudflare Worker secret. Never commit the value or place it in browser JavaScript or firmware source. The current web manager asks the operator to enter the token at runtime; this is a prototype authentication flow, not a production user-login system.

## API starter

All API routes below require `Authorization: Bearer <DEVICE_API_TOKEN>`, except the health check.

- `GET /health` — health check.
- `GET /api/files` — list stored objects (up to 50 per request).
- `POST /api/files?name=<filename>` — upload raw request body.
- `GET /api/files/<key>` — retrieve an object.
- `GET /api/gallery?limit=<1-100>&compact=1` — list image objects; defaults to 100. `compact=1` returns only JPEG image keys and original names. The ESP32 requests 12 compact entries to reduce JSON and heap use.
- `GET /api/wallpaper` — read the selected wallpaper key.
- `PUT /api/wallpaper` — select a stored image; JSON body: `{"key":"<object-key>"}`.

The wallpaper selection is stored in R2 at `system/wallpaper.json`. Original image files remain unchanged.

## Security and production work

The current prototype uses a shared bearer token and permissive CORS to simplify bring-up. Do not treat CORS as authentication. Before public deployment, restrict CORS to the real manager origin, add per-device identity and short-lived authorization, quotas, robust pagination, resumable/multipart uploads for large files, metadata persistence, and short-lived download authorization. Never expose the long-lived device secret in a public website.

## Device integration status

The API and browser manager can upload images, list the Cloud Gallery, preview images, and save the selected wallpaper key. ESP32 firmware download/rendering is a separate implementation stage and is not yet included in the current bring-up firmware.
