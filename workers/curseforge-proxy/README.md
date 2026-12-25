# Endstone Manager — CurseForge Bedrock Gateway

Lightweight, read-only, edge-cached Cloudflare Worker that proxies official CurseForge API v1 calls for **Minecraft Bedrock (`gameId=78022`)** so Endstone Manager users never have to paste an API key.

## Security & Compliance
- **Zero secrets in source control:** The CurseForge API key is stored only in Cloudflare's encrypted Worker secret binding (`CURSEFORGE_API_KEY`).
- **Pinned to Bedrock (`78022`):** Rejects arbitrary routes, non-GET methods, skin class `6925`, and oversized queries.
- **Author attribution preserved:** Returns CurseForge's official JSON and CDN URLs untouched so external-download flags and download counts remain intact.
- **Edge caching:** Search cached 10 min, file lists 5 min, categories 1 hour, download URLs 2 min.

## Routes
- `GET /health` — status check (never exposes secrets)
- `GET /v1/categories` — Bedrock categories
- `GET /v1/mods/search` — paginated search (`sortField`, `index`, `pageSize <= 50`, `classId`, `searchFilter`)
- `GET /v1/mods/:modId/files` — project files (`pageSize <= 50`)
- `GET /v1/mods/:modId/files/:fileId/download-url` — official CDN download URL

## Manual Deploy / Rotate Secret
```bash
cd workers/curseforge-proxy
npx wrangler secret put CURSEFORGE_API_KEY
npx wrangler deploy
```

> Rotate the key immediately in `console.curseforge.com` if it was ever shared outside Cloudflare secrets.
