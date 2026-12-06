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

Set `DEVICE_API_TOKEN` as a Cloudflare Worker secret. Never commit the value or place it in browser JavaScript or firmware source.

## API starter

- `GET /health` — health check.
- `GET /api/files` — list stored objects (requires bearer token).
- `POST /api/files?name=<filename>` — upload raw request body (requires bearer token).
- `GET /api/files/<key>` — retrieve object (requires bearer token).

This starter API is intentionally simple. Before public deployment add per-device identity, quotas, robust pagination, resumable/multipart uploads for large files, metadata persistence, and short-lived download authorization. Configure CORS for the actual manager origin before production.
