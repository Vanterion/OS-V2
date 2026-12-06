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

    if (!authorized(request, env)) return reply({ error: "Unauthorized" }, 401);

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
      let body: { key?: unknown };
      try {
        body = await request.json() as { key?: unknown };
      } catch {
        return reply({ error: "Expected JSON body" }, 400);
      }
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
      const object = await env.MEDIA_BUCKET.get(key);
      if (!object) return reply({ error: "Not found" }, 404);
      const headers = new Headers({ ...corsHeaders, ...cors });
      object.writeHttpMetadata(headers);
      headers.set("etag", object.httpEtag);
      headers.set("cache-control", "private, no-store");
      return new Response(object.body, { headers });
    }

    return reply({ error: "Not found" }, 404);
  },
};
