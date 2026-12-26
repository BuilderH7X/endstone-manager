# Endstone Manager v1.9.1

**Endstone Manager v1.9.1** is a focused polish update following **v1.9.0** that restores smooth, responsive animations across the **Notification Center** and **in-app toast notifications**.

For full version history, see [CHANGELOG.md](https://github.com/BuilderH7X/endstone-manager/blob/main/CHANGELOG.md) and the [v1.9.0 Public Improvements Guide](https://github.com/BuilderH7X/endstone-manager/blob/main/docs/v1.9.0-public-improvements.md).

## Animation & UI Fixes
- **Notification Center Open & Close:** The Notifications panel now smoothly slides and fades in when opened (fixed a visibility ordering bug that skipped the open animation) and cleanly slides and fades out when closed without leaving an invisible click-blocker.
- **Staggered Notification Card Entrances:** Opening the Notifications panel or switching filters/categories now gently staggers visible cards into view, and newly arriving alerts smoothly slide and fade into the list.
- **Smooth Card Hover, Read & Dismiss Transitions:** Notification cards now smoothly animate hover highlights and unread-to-read state changes instead of snapping, and dismissing a notification (`×` or **Remove recent**) smoothly fades and collapses the card.
- **Animated Undo Bar:** The inline **Undo** bar now slides and fades smoothly in and out when you remove a notification.
- **In-App Toast Notifications:** Toasts now slide and fade smoothly both when appearing and when auto-hiding, and Warning/Critical diagnostic toasts keep their entrance animation instead of cancelling it immediately.

## Downloads & Upgrade Instructions
- **Windows x64:** Run `EndstoneManager-1.9.1-Windows-x64-Setup.exe` (upgrades cleanly from `v1.9.0` while preserving your servers and worlds) or extract `EndstoneManager-1.9.1-Windows-x64-Portable.zip`.
- **Linux x86-64:** Extract `EndstoneManager-1.9.1-Linux-x86_64.tar.gz` and launch with `./launch.sh`.
- Verify downloads using the attached `SHA256SUMS` file.

## Attribution & License
- **Endstone Manager** is licensed under the **Apache License 2.0** (`LICENSE`).
- World Preparation in Endstone Optimizer includes portions derived from **Chunkize v2.0.0** (MIT License, Copyright (c) 2026 ozz). Special thanks to **ozz (`ozorical`)** for providing Chunkize free for everyone!
