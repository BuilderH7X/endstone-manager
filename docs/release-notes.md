# Endstone Manager v1.3.0 — The Experience Update

> **Release Candidate** — Ready for owner review before replacing `v1.2.0` as the public stable release.

Endstone Manager **v1.3.0 — The Experience Update** delivers a smoother, faster, simpler, and much better-looking desktop experience for Minecraft Bedrock server owners on Windows and Linux.

---

## ✨ Major Highlights

- **Instant, Glitch-Free Navigation**: Fixed the flashing secondary window bug when switching tabs and made opening Content dramatically faster with background inventory caching.
- **Redesigned Dashboard & First-Time Setup**: A welcoming setup screen replaces empty cards for new users, while active servers feature a clean overview with status, 6 key metrics, one-click Quick Actions, an explicit Health badge, recent activity, a collapsible Live Console preview, and a `Customize` menu.
- **Simplified Performance Overview**: Leads with 6 easy-to-read KPI cards clearly separating Server vs. Manager CPU and RAM, an embedded Live–24h historical graph preserving lag spikes, and a collapsible `Advanced Diagnostics` panel.
- **Bold Typography & Custom Fonts**: Ships offline with bold **Inter** typography (plus Manrope, Outfit, Noto Sans, Noto Sans Arabic, and **JetBrains Mono** for the Console) and lets you import your own `.ttf`, `.otf`, `.ttc`, or `.otc` fonts with live previews — no restart required.
- **Unified Native Animations**: Smooth, interruptible transitions across tabs, toggles, expandable sections, buttons, loading skeletons, and dialogs, with `Off`, `Reduced`, `Balanced`, and `Ultra` quality presets, speed scaling (`0.5×–2.0×`), and OS reduced-motion support.
- **All-in-One Updates Hub**: Permanent **Settings → Updates** tab with live upstream version checks, safe self-updating with automatic rollback, paired server runtime upgrades with pre-update backups, Release History, and a What's New dialog.
- **Working Native Marketplace & Accurate Add-on Compatibility**: Built-in MCPEDL browsing and direct downloads, improved CurseForge Bedrock filtering, PlayFab Catalog V2 integration, rebuilt Extensions cards, and separated Bedrock add-on vs. native plugin compatibility checks.

## 🎨 UI, Themes & Customization

- Refined obsidian-neutral **Dark** theme and intentional **Light** theme (including fixed Light-mode sidebar contrast over the artwork).
- Default **Endstone Purple** accent with 7 built-in presets (Endstone Purple, Amethyst, Ocean Blue, Emerald, Crimson, Amber, Monochrome) plus a custom color picker with automatic contrast safeguards.
- Favorite server pinning in the sidebar switcher with unsaved-configuration prompts when switching servers.
- Verified crisp layout across **100%, 125%, 150%, 175%, and 200%** Windows display scaling and Arabic RTL.

## ⚙️ Server Configuration & Creation

- Clearer **Save & Apply…**, **Save & Restart…**, and **Cancel / Discard** controls in Configuration while preserving unknown `server.properties` entries verbatim.
- Explicit, confirmation-gated **Configure Windows Firewall…** helper in the Server Creation Wizard targeting only your server executable and inbound UDP port(s). It never disables Windows Firewall.

## ⚡ Performance Summary (Measured on Windows 11 x64)

- **Faster Cold & Warm Launch**: `471 ms` cold / `388 ms` warm first window (vs. `1,872 ms` / `373 ms` in `v1.2.0` and `436 ms` / `390 ms` in `v1.1.0`).
- **4× Lower Steady Idle CPU**: `0.39%` single-core (`0.03%` host) steady idle CPU (vs. `1.56%` / `0.13%` in `v1.2.0`).
- **Lean Memory with On-Demand Fonts**: Only your active fonts and language fallback load at startup, keeping warm idle working set at **`83.5 MiB`** (`93.8 MiB` cold) — within `+7.7 MiB` of `v1.2.0` (`75.8 MiB`) while shipping 6 offline variable font families.
- **Smooth 60 FPS Transitions**: `14.57 ms` median frame interval (`17.17 ms` P95, `19.12 ms` max).
- **Zero-Drop Console Burst**: `79,268 rows/s` standalone (`71,116 rows/s` with simultaneous monitoring), `0` disk drops.
- **Real Add-on Activation Verified**: Tested a 20-package Bedrock add-on corpus against a real Bedrock Dedicated Server (`1.26.70.3`) world — confirming Pack Stack loading, safe rejection of incompatible/malformed packages, clean shutdown, and full rollback.

## 🔒 Security & Privacy

- HTTPS + `SHA256SUMS` verification for self-updates and runtime downloads, blocking path traversal and missing checksums.
- Safe font importing (`≤ 25 MiB`, format header check, never executed, never deletes source files, preserved across updates).
- Sanitized remote Markdown inside Updates and What's New viewers.
- Redacted API keys and tokens in diagnostic reports and logs; zero embedded third-party credentials.

## ⚠️ Known Limitations

- **Minecraft Marketplace (PlayFab Catalog V2)** and **CurseForge** require your own authorized credentials (no embedded keys or DRM decryption).
- **Linux system-managed packages** (`/usr`) use your OS package manager instead of in-place self-replacement.
- **Original LeviLamina DLL execution on Endstone** and **live in-process LeviLamina database save holds** remain intentionally disabled for stability.
- **6-hour / 24-hour graph ranges** display samples within the active memory retention window.

## 📦 Downloads & Upgrade Instructions

1. Download the package for your platform from [GitHub Releases](https://github.com/BuilderH7X/endstone-manager/releases) and verify it against `SHA256SUMS`:
   - Windows x64 Installer (`EndstoneManager-1.3.0-Windows-x64-Setup.exe`)
   - Windows x64 Portable (`EndstoneManager-1.3.0-Windows-x64-Portable.zip`)
   - Linux x86-64 (`EndstoneManager-1.3.0-Linux-x86_64.tar.gz`)
2. Stop any running servers before upgrading. Existing settings, registered servers, backups, and imported custom fonts are preserved automatically.

## 📜 Full Changelog

See [`CHANGELOG.md`](../CHANGELOG.md) for the complete history of changes.
