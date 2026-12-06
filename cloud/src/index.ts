interface Env {
  MEDIA_BUCKET: R2Bucket;
  DEVICE_API_TOKEN: string;
}

function json(data: unknown, status = 200): Response {
  return new Response(JSON.stringify(data), {
    status,
    headers: { "content-type": "application/json; charset=utf-8", "cache-control": "no-store" },
  });
}

function authorized(request: Request, env: Env): boolean {
  const header = request.headers.get("authorization") || "";
  const token = env.DEVICE_API_TOKEN;
  return Boolean(token) && header === `Bearer ${token}`;
}

function safeName(input: string): string {
  const leaf = input.split(/[\\/]/).pop() || "upload.bin";
  return leaf.normalize("NFKC").replace(/[^a-zA-Z0-9._ -]/g, "_").slice(0, 120) || "upload.bin";
}

export default {
  async fetch(request: Request, env: Env): Promise<Response> {
    const url = new URL(request.url);
    if (url.pathname === "/health" && request.method === "GET") {
      return json({ ok: true, service: "VANTERION VISION Cloud API" });
    }

    if (!authorized(request, env)) return json({ error: "Unauthorized" }, 401);

    if (url.pathname === "/api/files" && request.method === "GET") {
      const cursor = url.searchParams.get("cursor") || undefined;
      const result = await env.MEDIA_BUCKET.list({ cursor, limit: 50 });
      return json({
        files: result.objects.map((o) => ({
          key: o.key, size: o.size, uploaded: o.uploaded.toISOString(),
          contentType: o.httpMetadata?.contentType || "application/octet-stream",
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
      const headers = new Headers();
      object.writeHttpMetadata(headers);
      headers.set("etag", object.httpEtag);
      headers.set("cache-control", "private, no-store");
      return new Response(object.body, { headers });
    }

    return json({ error: "Not found" }, 404);
  },
};
