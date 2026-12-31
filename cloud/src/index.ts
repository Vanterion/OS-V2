interface Env {
  MEDIA_BUCKET: R2Bucket;
  DEVICE_API_TOKEN: string;
  WEB_MANAGER_ORIGIN?: string;
}

const WALLPAPER_KEY = "system/wallpaper.json";
const corsHeaders = {
  "access-control-allow-methods": "GET, POST, PUT, OPTIONS",
  "access-control-allow-headers": "authorization, content-type, range",
  "access-control-max-age": "86400",
};

function allowedCors(request: Request, env: Env): Record<string, string> {
  const origin = request.headers.get("origin");
  if (!origin || !env.WEB_MANAGER_ORIGIN || origin !== env.WEB_MANAGER_ORIGIN) return {};
  return { "access-control-allow-origin": origin, "vary": "Origin" };
}

function json(data: unknown, status = 200, cors: Record<string, string> = {}): Response {
  return new Response(JSON.stringify(data), {
    status,
    headers: {
      ...corsHeaders,
      ...cors,
      "content-type": "application/json; charset=utf-8",
      "cache-control": "no-store",
    },
  });
}

async function constantTimeEqual(left: string, right: string): Promise<boolean> {
  const encoder = new TextEncoder();
  const [a, b] = await Promise.all([
    crypto.subtle.digest("SHA-256", encoder.encode(left)),
    crypto.subtle.digest("SHA-256", encoder.encode(right))
  ]);
  const x = new Uint8Array(a);
  const y = new Uint8Array(b);
  let mismatch = 0;
  for (let i = 0; i < x.length; i++) mismatch |= x[i] ^ y[i];
  return mismatch === 0;
}

async function authorized(request: Request, env: Env): Promise<boolean> {
  const header = request.headers.get("authorization") || "";
  return Boolean(env.DEVICE_API_TOKEN) && await constantTimeEqual(header, `Bearer ${env.DEVICE_API_TOKEN}`);
}

async function readBoundedJson(request: Request, maxBytes: number): Promise<{ ok: true; value: unknown } | { ok: false; tooLarge: boolean }> {
  const contentLength = request.headers.get("Content-Length");
  if (contentLength !== null) {
    const declared = Number(contentLength);
    if (!Number.isSafeInteger(declared) || declared < 0) return { ok: false, tooLarge: false };
    if (declared > maxBytes) return { ok: false, tooLarge: true };
  }
  if (!request.body) return { ok: false, tooLarge: false };
  const reader = request.body.getReader();
  const chunks: Uint8Array[] = [];
  let total = 0;
  try {
    while (true) {
      const { done, value } = await reader.read();
      if (done) break;
      total += value.byteLength;
      if (total > maxBytes) {
        await reader.cancel().catch(() => {});
        return { ok: false, tooLarge: true };
      }
      chunks.push(value);
    }
  } catch {
    return { ok: false, tooLarge: false };
  } finally {
    reader.releaseLock();
  }
  const bytes = new Uint8Array(total);
  let offset = 0;
  for (const chunk of chunks) {
    bytes.set(chunk, offset);
    offset += chunk.byteLength;
  }
  try {
    return { ok: true, value: JSON.parse(new TextDecoder("utf-8", { fatal: true }).decode(bytes)) };
  } catch {
    return { ok: false, tooLarge: false };
  }
}

function safeName(input: string): string {
  const leaf = input.split(/[\\\\/]/).pop() || "upload.bin";
  return leaf.normalize("NFKC").replace(/[^a-zA-Z0-9._ -]/g, "_").slice(0, 120) || "upload.bin";
}

function isImage(contentType: string): boolean {
  return contentType.toLowerCase().startsWith("image/");
}

export default {
  async fetch(request: Request, env: Env): Promise<Response> {
    const url = new URL(request.url);
    const cors = allowedCors(request, env);
    const origin = request.headers.get("origin");
    const isAllowedOrigin = !origin || Boolean(cors["access-control-allow-origin"]);
    const reply = (data: unknown, status = 200) => json(data, status, cors);

    if (request.method === "OPTIONS") {
      if (!isAllowedOrigin) return new Response(null, { status: 403 });
      return new Response(null, { status: 204, headers: { ...corsHeaders, ...cors } });
    }

    if (url.pathname === "/health" && request.method === "GET") {
      return reply({ ok: true, service: "VANTERION VISION Cloud API" });
    }

    if (!await authorized(request, env)) return reply({ error: "Unauthorized" }, 401);

    if (url.pathname === "/api/gallery" && request.method === "GET") {
      const cursor = url.searchParams.get("cursor") || undefined;
      const requestedLimit = Number(url.searchParams.get("limit") || 100);
      const limit = Number.isFinite(requestedLimit)
        ? Math.min(100, Math.max(1, Math.floor(requestedLimit)))
        : 100;
      const result = await env.MEDIA_BUCKET.list({ cursor, limit });
      const compact = url.searchParams.get("compact") === "1";
      const images = result.objects
        .filter((o) => compact
          ? /^image\/jpe?g/i.test(o.httpMetadata?.contentType || "")
          : isImage(o.httpMetadata?.contentType || ""))
        .map((o) => compact
          ? {
              key: o.key,
              originalName: o.customMetadata?.originalName || o.key,
            }
          : {
              key: o.key,
              size: o.size,
              uploaded: o.uploaded.toISOString(),
              contentType: o.httpMetadata?.contentType || "application/octet-stream",
              originalName: o.customMetadata?.originalName || o.key,
            });
      return reply({ images, cursor: result.truncated ? result.cursor : null });
    }

    if (url.pathname === "/api/wallpaper" && request.method === "GET") {
      const object = await env.MEDIA_BUCKET.get(WALLPAPER_KEY);
      if (!object) return reply({ key: null });
      try {
        return reply(await object.json<{ key: string; updatedAt?: string }>());
      } catch {
        return reply({ error: "Wallpaper setting is invalid" }, 500);
      }
    }

    if (url.pathname === "/api/wallpaper" && request.method === "PUT") {
      if (!(request.headers.get("Content-Type") || "").includes("application/json")) {
        return reply({ error: "Expected application/json" }, 415);
      }
      const parsed = await readBoundedJson(request, 8192);
      if (!parsed.ok) return reply({ error: parsed.tooLarge ? "Request body too large" : "Invalid JSON body" }, parsed.tooLarge ? 413 : 400);
      if (!parsed.value || typeof parsed.value !== "object" || Array.isArray(parsed.value)) {
        return reply({ error: "Expected JSON object" }, 400);
      }
      const body = parsed.value as { key?: unknown };
      if (typeof body.key !== "string" || !body.key || body.key.includes("..") || body.key.startsWith("system/")) {
        return reply({ error: "Invalid image key" }, 400);
      }
      const image = await env.MEDIA_BUCKET.head(body.key);
      if (!image || !isImage(image.httpMetadata?.contentType || "")) {
        return reply({ error: "Image not found or unsupported" }, 404);
      }
      const setting = { key: body.key, updatedAt: new Date().toISOString() };
      await env.MEDIA_BUCKET.put(WALLPAPER_KEY, JSON.stringify(setting), {
        httpMetadata: { contentType: "application/json; charset=utf-8" },
      });
      return reply({ ok: true, ...setting });
    }

    if (url.pathname === "/api/media" && request.method === "GET") {
      const type = url.searchParams.get("type") || "audio";
      if (type !== "audio" && type !== "video") return reply({ error: "type must be audio or video" }, 400);
      const requestedLimit = Number(url.searchParams.get("limit") || 16);
      const limit = Number.isFinite(requestedLimit) ? Math.min(32, Math.max(1, Math.floor(requestedLimit))) : 16;
      const result = await env.MEDIA_BUCKET.list({ limit: 1000 });
      const allowed = type === "audio"
        ? new Set(["audio/mpeg", "audio/mp3"])
        : new Set(["video/mjpeg", "video/x-motion-jpeg"]);
      const extensions = type === "audio" ? [".mp3"] : [".mjpeg", ".mjpg"];
      const files = result.objects
        .filter((o) => !o.key.startsWith("system/"))
        .filter((o) => {
          const contentType = (o.httpMetadata?.contentType || "").toLowerCase();
          const name = (o.customMetadata?.originalName || o.key).toLowerCase();
          return allowed.has(contentType) || extensions.some((ext) => name.endsWith(ext));
        })
        .slice(0, limit)
        .map((o) => ({
          key: o.key,
          name: o.customMetadata?.originalName || o.key,
          size: o.size,
          contentType: o.httpMetadata?.contentType || "application/octet-stream",
          uploaded: o.uploaded.toISOString(),
        }));
      return reply({ type, files, count: files.length, truncated: result.truncated });
    }

    if (url.pathname === "/api/files" && request.method === "GET") {
      const cursor = url.searchParams.get("cursor") || undefined;
      const result = await env.MEDIA_BUCKET.list({ cursor, limit: 50 });
      return reply({
        files: result.objects.map((o) => ({
          key: o.key,
          size: o.size,
          uploaded: o.uploaded.toISOString(),
          contentType: o.httpMetadata?.contentType || "application/octet-stream",
          originalName: o.customMetadata?.originalName || o.key,
        })),
        cursor: result.truncated ? result.cursor : null,
      });
    }

    if (url.pathname === "/api/files" && request.method === "POST") {
      const name = safeName(url.searchParams.get("name") || "upload.bin");
      if (!request.body) return reply({ error: "Missing file body" }, 400);
      const key = `${crypto.randomUUID()}-${name}`;
      const contentType = request.headers.get("content-type") || "application/octet-stream";
      await env.MEDIA_BUCKET.put(key, request.body, {
        httpMetadata: { contentType },
        customMetadata: { originalName: name },
      });
      return reply({ ok: true, key, name, contentType }, 201);
    }

    if (url.pathname.startsWith("/api/files/") && request.method === "GET") {
      const key = decodeURIComponent(url.pathname.slice("/api/files/".length));
      if (!key || key.includes("..")) return reply({ error: "Invalid key" }, 400);
      const rangeHeader = request.headers.get("range");
      if (rangeHeader) {
        const match = /^bytes=(\d*)-(\d*)$/.exec(rangeHeader.trim());
        if (!match || (!match[1] && !match[2])) return reply({ error: "Invalid byte range" }, 416);
        const head = await env.MEDIA_BUCKET.head(key);
        if (!head) return reply({ error: "Not found" }, 404);
        const size = head.size;
        let offset = match[1] ? Number(match[1]) : Math.max(0, size - Number(match[2]));
        let end = match[1] && match[2] ? Number(match[2]) : size - 1;
        if (!Number.isSafeInteger(offset) || !Number.isSafeInteger(end) || offset < 0 || offset >= size || end < offset) {
          return new Response(null, { status: 416, headers: { "content-range": `bytes */${size}` } });
        }
        end = Math.min(end, size - 1);
        const object = await env.MEDIA_BUCKET.get(key, { range: { offset, length: end - offset + 1 } });
        if (!object) return reply({ error: "Not found" }, 404);
        const headers = new Headers({ ...corsHeaders, ...cors });
        object.writeHttpMetadata(headers);
        headers.set("accept-ranges", "bytes");
        headers.set("content-range", `bytes ${offset}-${end}/${size}`);
        headers.set("content-length", String(end - offset + 1));
        headers.set("etag", object.httpEtag);
        headers.set("cache-control", "private, no-store");
        return new Response(object.body, { status: 206, headers });
      }
      const object = await env.MEDIA_BUCKET.get(key);
      if (!object) return reply({ error: "Not found" }, 404);
      const headers = new Headers({ ...corsHeaders, ...cors });
      object.writeHttpMetadata(headers);
      headers.set("accept-ranges", "bytes");
      headers.set("etag", object.httpEtag);
      headers.set("cache-control", "private, no-store");
      return new Response(object.body, { headers });
    }

    return reply({ error: "Not found" }, 404);
  },
};
