# Endstone Manager v1.7.1

**Endstone Manager v1.7.1** delivers **zero-setup CurseForge Bedrock browsing** via a built-in caching gateway, **refined LeviLamina-inspired motion & pill sliders** (with silent tabs and zero particle clutter), and a **major UI cleanup pass** with centered tabs, compact toolbars, and crisp vector chevrons across the entire app.

## Highlights

- **Zero-Key CurseForge Bedrock Portal:**
  - Powered transparently by the built-in Cloudflare Worker gateway (`endstone-curseforge-proxy.builderh7x.workers.dev`) — zero API keys in the binary, zero setup prompts, and no API key configuration clutter in the UI.
  - Removed the redundant `Extension` and `Real-Time Sync` badges and `Check Updates & Sync` button; a single **Refresh** button fetches fresh listings live from upstream.
- **Centered Tabs, Cleaner Workspaces & Compact Toolbars:**
  - **Auto-Sized Centered `SectionTabs`:** Workspace tab bars now shrink-wrap tightly to their visible tabs and center horizontally across Content, Performance, Configuration, Worlds, and Settings.
  - **Streamlined Content Workspace:** Removed the redundant **Extensions** tab (`MCPEDL` and `CurseForge` are now permanently active built-in tabs alongside `Plugins & Mods`, `Add-ons`, and `Compatibility`), redirecting legacy `extensions` links smoothly to `MCPEDL`.
  - **Compact 2-Row Search & Filter Bars:** Rebuilt `MCPEDL` and `CurseForge` control bars (dropping the `Popular:` tag clutter row and replacing the segmented CurseForge sort control with a dropdown), and tightened `Plugins & Mods` and `Add-ons` toolbars so buttons never clip even at narrow widths (900px–940px).
  - **Focused `Motion & Effects` Settings:** Removed the preview sandbox and 25-VFX demo card so the page only shows practical controls (enable, quality/reduced motion, speed slider, OS preference, adaptive safeguard, and scope toggles).
  - **Cleaner Dashboard & Performance Views:** Removed the extra runtime version line and duplicate `Offline` status pill from the Dashboard hero card, compacted `Server Performance` into aligned rows with carded charts, shortened the `Multicore` notice to one line with a balanced 4×2 core grid (no orphan row), and fixed the `Performance > Overview` KPI tile entrance overlap.
  - **Crisp Vector Chevrons:** Added high-DPI dark/light SVG chevrons for all dropdowns (with tightened padding) and updated the sidebar server switcher and expandable section arrows.
- **Motion & Input Polish:**
  - Added LeviLamina-inspired glowing pill sliders globally, directional header entrances, smooth card hover rims, `OutQuint` non-overshooting card settle animations that restore geometry cleanly on cancel, silenced tab/sidebar click sounds, removed particle/confetti bursts, and fixed the stuck two-arrow resize cursor on tabs.

## Supported Platforms

- **Windows x64** — Setup installer (`EndstoneManager-1.7.1-Windows-x64-Setup.exe`) and portable ZIP (`EndstoneManager-1.7.1-Windows-x64-Portable.zip`).
- **Linux x86-64** — Portable tarball (`EndstoneManager-1.7.1-Linux-x86_64.tar.gz`) with desktop launcher script.
- **Bundled Companions:** Endstone `0.11.17` and `0.11.18` companion bridges are included inside all official packages.

Verify all downloaded files against `SHA256SUMS`.

## Third-Party Attributions

- Design token values adapted from **Fluent-Qt** (`calvinhxx/Fluent-Qt`, MIT License).
- Layout and usability craft principles informed by **Impeccable** (`pbakaus/impeccable`, Apache-2.0).
- See `THIRD-PARTY-NOTICES.txt` for full notices.
