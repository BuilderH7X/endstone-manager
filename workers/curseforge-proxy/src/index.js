// Read-only, edge-cached CurseForge Bedrock (gameId=78022) gateway for Endstone Manager.
// Secrets are injected solely via Cloudflare Worker secret binding: CURSEFORGE_API_KEY.

const CURSEFORGE_BASE = "https://api.curseforge.com/v1";
const BEDROCK_GAME_ID = "78022";
const EXCLUDED_SKIN_CLASS_ID = "6925";
const ALLOWED_CLASS_IDS = new Set(["4984", "6929", "6913", "6940"]);
const ALLOWED_SORT_FIELDS = new Set(["2", "3", "6"]);
const MAX_PAGE_SIZE = 50;
const MAX_SEARCH_LEN = 120;

const SEARCH_TTL_SECONDS = 600;   // 10 minutes
const FILES_TTL_SECONDS = 300;    // 5 minutes
const CATS_TTL_SECONDS = 3600;    // 1 hour
const DL_TTL_SECONDS = 120;       // 2 minutes

function jsonResponse(body, status = 200, extraHeaders = {}) {
  return new Response(JSON.stringify(body), {
    status,
    headers: {
      "content-type": "application/json; charset=utf-8",
      "x-content-type-options": "nosniff",
      ...extraHeaders,
    },
  });
}

function logEvent(level, payload) {
  const line = JSON.stringify({ level, ...payload });
  if (level === "error") console.error(line);
  else console.log(line);
}

function isAllowedClient(request) {
  const ua = request.headers.get("user-agent") || "";
  return ua.startsWith("EndstoneManager/");
}

function clampInt(raw, min, max, fallback) {
  if (raw === null || raw === "") return fallback;
  const n = Number.parseInt(raw, 10);
  if (!Number.isFinite(n)) return fallback;
  return Math.max(min, Math.min(max, n));
}

function buildUpstreamRequest(url) {
  const path = url.pathname;

  if (path === "/v1/categories") {
    const target = new URL(`${CURSEFORGE_BASE}/categories`);
    target.searchParams.set("gameId", BEDROCK_GAME_ID);
    return { target, ttl: CATS_TTL_SECONDS, route: "categories" };
  }

  if (path === "/v1/mods/search") {
    const target = new URL(`${CURSEFORGE_BASE}/mods/search`);
    target.searchParams.set("gameId", BEDROCK_GAME_ID);
    target.searchParams.set("sortOrder", "desc");

    const sortRaw = url.searchParams.get("sortField") || "3";
    target.searchParams.set("sortField", ALLOWED_SORT_FIELDS.has(sortRaw) ? sortRaw : "3");

    const pageSize = clampInt(url.searchParams.get("pageSize"), 1, MAX_PAGE_SIZE, 24);
    const index = clampInt(url.searchParams.get("index"), 0, 9950, 0);
    target.searchParams.set("pageSize", String(pageSize));
    target.searchParams.set("index", String(index));

    const classRaw = (url.searchParams.get("classId") || "").trim();
    if (classRaw && classRaw !== EXCLUDED_SKIN_CLASS_ID && ALLOWED_CLASS_IDS.has(classRaw)) {
      target.searchParams.set("classId", classRaw);
    }

    const searchRaw = (url.searchParams.get("searchFilter") || "").trim();
    if (searchRaw) {
      target.searchParams.set("searchFilter", searchRaw.slice(0, MAX_SEARCH_LEN));
    }

    return { target, ttl: SEARCH_TTL_SECONDS, route: "search" };
  }

  const filesMatch = path.match(/^\/v1\/mods\/(\d{1,12})\/files$/);
  if (filesMatch) {
    const modId = filesMatch[1];
    const target = new URL(`${CURSEFORGE_BASE}/mods/${modId}/files`);
    const pageSize = clampInt(url.searchParams.get("pageSize"), 1, MAX_PAGE_SIZE, 20);
    target.searchParams.set("pageSize", String(pageSize));
    return { target, ttl: FILES_TTL_SECONDS, route: "files" };
  }

  const dlMatch = path.match(/^\/v1\/mods\/(\d{1,12})\/files\/(\d{1,12})\/download-url$/);
  if (dlMatch) {
    const [, modId, fileId] = dlMatch;
    const target = new URL(`${CURSEFORGE_BASE}/mods/${modId}/files/${fileId}/download-url`);
    return { target, ttl: DL_TTL_SECONDS, route: "download-url" };
  }

  return null;
}

export default {
  async fetch(request, env, ctx) {
    const url = new URL(request.url);

    if (request.method !== "GET" && request.method !== "HEAD") {
      return jsonResponse({ error: "Method not allowed" }, 405, { allow: "GET, HEAD" });
    }

    if (url.pathname === "/health" || url.pathname === "/") {
      return jsonResponse({
        ok: true,
        service: "endstone-curseforge-proxy",
        gameId: Number(BEDROCK_GAME_ID),
        configured: Boolean(env.CURSEFORGE_API_KEY),
      });
    }

    if (!isAllowedClient(request)) {
      logEvent("info", { event: "rejected_client", path: url.pathname });
      return jsonResponse({ error: "Endstone Manager client required" }, 403);
    }

    if (!env.CURSEFORGE_API_KEY) {
      logEvent("error", { event: "missing_secret", binding: "CURSEFORGE_API_KEY" });
      return jsonResponse({ error: "Gateway secret is not configured" }, 503);
    }

    const mapped = buildUpstreamRequest(url);
    if (!mapped) {
      return jsonResponse({ error: "Route not found" }, 404);
    }

    const cacheKey = new Request(mapped.target.toString(), { method: "GET" });
    const cache = caches.default;

    try {
      const cached = await cache.match(cacheKey);
      if (cached) {
        logEvent("info", { event: "cache_hit", route: mapped.route });
        const hitHeaders = new Headers(cached.headers);
        hitHeaders.set("x-endstone-cache", "HIT");
        hitHeaders.set("x-content-type-options", "nosniff");
        return new Response(request.method === "HEAD" ? null : cached.body, {
          status: cached.status,
          headers: hitHeaders,
        });
      }

      const upstream = await fetch(mapped.target.toString(), {
        method: "GET",
        headers: {
          "x-api-key": env.CURSEFORGE_API_KEY,
          accept: "application/json",
          "user-agent": "EndstoneManager-Gateway/1.0",
        },
        cf: {
          cacheEverything: false,
        },
      });

      const outHeaders = new Headers({
        "content-type": upstream.headers.get("content-type") || "application/json; charset=utf-8",
        "cache-control": `public, max-age=${mapped.ttl}, s-maxage=${mapped.ttl}`,
        "x-endstone-cache": "MISS",
        "x-content-type-options": "nosniff",
      });

      if (!upstream.ok) {
        logEvent("info", {
          event: "upstream_non_ok",
          route: mapped.route,
          status: upstream.status,
        });
        outHeaders.set("cache-control", "no-store");
        return new Response(request.method === "HEAD" ? null : upstream.body, {
          status: upstream.status,
          headers: outHeaders,
        });
      }

      // Stream response cleanly while populating the edge cache asynchronously.
      const response = new Response(upstream.body, {
        status: upstream.status,
        headers: outHeaders,
      });
      if (request.method === "GET") {
        const toCache = response.clone();
        ctx.waitUntil(cache.put(cacheKey, toCache));
      }
      logEvent("info", { event: "upstream_ok", route: mapped.route, status: upstream.status });
      return request.method === "HEAD"
        ? new Response(null, { status: upstream.status, headers: outHeaders })
        : response;
    } catch (err) {
      logEvent("error", {
        event: "proxy_error",
        route: mapped.route,
        error: err instanceof Error ? err.message : String(err),
      });
      return jsonResponse({ error: "Upstream CurseForge request failed" }, 502);
    }
  },
};
