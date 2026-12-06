interface Env {
  MEDIA_BUCKET: R2Bucket;
  DEVICE_API_TOKEN: string;
}

const WALLPAPER_KEY = "system/wallpaper.json";
const corsHeaders = {
  "access-control-allow-origin": "*",
  "access-control-allow-methods": "GET, POST, PUT, OPTIONS",
  "access-control-allow-headers": "authorization, content-type, range",
  "access-control-max-age": "86400",
};

function json(data: unknown, status = 200): Response {
  return new Response(JSON.stringify(data), {
    status,
    headers: {
      ...corsHeaders,
      "content-type": "application/json; charset=utf-8",
      "cache-control": "no-store",
    },
  });
}

function authorized(request: Request, env: Env): boolean {
  const header = request.headers.get("authorization") || "";
  return Boolean(env.DEVICE_API_TOKEN) && header === `Bearer ${env.DEVICE_API_TOKEN}`;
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

    if (request.method === "OPTIONS") {
      return new Response(null, { status: 204, headers: corsHeaders });
    }

    if (url.pathname === "/health" && request.method === "GET") {
      return json({ ok: true, service: "VANTERION VISION Cloud API" });
    }

    if (!authorized(request, env)) return json({ error: "Unauthorized" }, 401);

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
          ? /^image\\/jpe?g/i.test(o.httpMetadata?.contentType || "")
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
      return json({ images, cursor: result.truncated ? result.cursor : null });
    }

    if (url.pathname === "/api/wallpaper" && request.method === "GET") {
      const object = await env.MEDIA_BUCKET.get(WALLPAPER_KEY);
      if (!object) return json({ key: null });
      try {
        return json(await object.json<{ key: string; updatedAt?: string }>());
      } catch {
        return json({ error: "Wallpaper setting is invalid" }, 500);
      }
    }

    if (url.pathname === "/api/wallpaper" && request.method === "PUT") {
      let body: { key?: unknown };
      try {
        body = await request.json() as { key?: unknown };
      } catch {
        return json({ error: "Expected JSON body" }, 400);
      }
      if (typeof body.key !== "string" || !body.key || body.key.includes("..") || body.key.startsWith("system/")) {
        return json({ error: "Invalid image key" }, 400);
      }
      const image = await env.MEDIA_BUCKET.head(body.key);
      if (!image || !isImage(image.httpMetadata?.contentType || "")) {
        return json({ error: "Image not found or unsupported" }, 404);
      }
      const setting = { key: body.key, updatedAt: new Date().toISOString() };
      await env.MEDIA_BUCKET.put(WALLPAPER_KEY, JSON.stringify(setting), {
        httpMetadata: { contentType: "application/json; charset=utf-8" },
      });
      return json({ ok: true, ...setting });
    }

    if (url.pathname === "/api/files" && request.method === "GET") {
      const cursor = url.searchParams.get("cursor") || undefined;
      const result = await env.MEDIA_BUCKET.list({ cursor, limit: 50 });
      return json({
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
      if (!request.body) return json({ error: "Missing file body" }, 400);
      const key = `${crypto.randomUUID()}-${name}`;
      const contentType = request.headers.get("content-type") || "application/octet-stream";
      await env.MEDIA_BUCKET.put(key, request.body, {
        httpMetadata: { contentType },
        customMetadata: { originalName: name },
      });
      return json({ ok: true, key, name, contentType }, 201);
    }

    if (url.pathname.startsWith("/api/files/") && request.method === "GET") {
      const key = decodeURIComponent(url.pathname.slice("/api/files/".length));
      if (!key || key.includes("..")) return json({ error: "Invalid key" }, 400);
      const object = await env.MEDIA_BUCKET.get(key);
      if (!object) return json({ error: "Not found" }, 404);
      const headers = new Headers(corsHeaders);
      object.writeHttpMetadata(headers);
      headers.set("etag", object.httpEtag);
      headers.set("cache-control", "private, no-store");
      return new Response(object.body, { headers });
    }

    return json({ error: "Not found" }, 404);
  },
};
