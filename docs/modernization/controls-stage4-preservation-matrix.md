# Endstone Manager — Stage 4/10 Controls Preservation Matrix

**Branch:** `codex/modernization-stage4-controls`  
**Verification Test:** `phase27-modernization-stage4` (`--modernization-stage4-test`) + full CTest suite (`38/38`)

| Requirement / Behavior | Mechanism | Automated Coverage | Status |
| --- | --- | --- | --- |
| Existing `ActionButton(text, icon, primary)` API compatibility | `Variant` enum defaults to `Primary`/`Secondary` from `primary` flag; existing callers untouched | Full Release build + `phase1..phase27` | `IMPLEMENTED AND VERIFIED` |
| `ActionButton` variants (`Primary`, `Secondary`, `Destructive`, `Success`, `Subtle`, `Loading`, `Disabled`) | Semantic `Theme` fill/border/text colors + `"btnPress"` + ripple + spinner | `phase27` showcase dark & light | `IMPLEMENTED AND VERIFIED` |
| `IconButton` drop-in replacement for `iconButton()` | `IconButton final : public QToolButton` returned from `iconButton(...)` | All 9 production call sites + `phase27` | `IMPLEMENTED AND VERIFIED` |
| `ToggleSwitch` rapid-toggle correctness | `AnimationEngine::animateScalar` cancels/reverses cleanly from live position; state never desyncs | `phase27` 10× rapid toggle + `MotionQuality::Off` toggle | `IMPLEMENTED AND VERIFIED` |
| `QCheckBox` & `QRadioButton` exclusivity and keyboard focus | Native Qt button/group semantics preserved; `1.5 px` solid `@FOCUS@` ring in QSS | `phase27` `QButtonGroup` exclusivity check | `IMPLEMENTED AND VERIFIED` |
| `QLineEdit` clipboard, text, RTL & validation state | `controls::setValidationState()` sets property + repolishes; QSS restores `@APP_FONT@` for general edits while preserving `@CONSOLE_FONT@` on `#consoleCommand` & `QPlainTextEdit` | `phase27` clipboard copy + `"error" → "valid"` recovery | `IMPLEMENTED AND VERIFIED` |
| `QProgressBar` logical value immutability | `SmoothProgressFilter` intercepts `QEvent::Paint` only; never writes `QProgressBar::value()` | `phase27` (`setValue(30)` check, `setValue(95)`, indeterminate `0..0`) | `IMPLEMENTED AND VERIFIED` |
| `QProgressBar` indeterminate pass-through | `eventFilter` returns `false` when `minimum() == 0 && maximum() == 0` | `phase27` indeterminate range switch | `IMPLEMENTED AND VERIFIED` |
| `StatusBadge` & `StatusDot` tone transitions | Custom paint + `AnimationEngine::animateColor` (no per-tone `setStyleSheet`); `hideEvent` cancels running animations | `phase27` tone switch (`Muted → Accent → Warning`, `warning → success`) | `IMPLEMENTED AND VERIFIED` |
| `InlineNotice` change feedback | `AnimationEngine::fade` (`0.72 → 1.0`) when updating visible notice | Full Release build + `phase21`/`phase27` | `IMPLEMENTED AND VERIFIED` |
| Large item-view performance (`2,000` rows) | Single shared `InteractiveItemDelegate` per view, zero per-row animation objects | `phase27` 2,000-row insert + sort + 50 selections + `scrollToBottom` | `IMPLEMENTED AND VERIFIED` |
| Console virtualization preserved | `controls::enhanceTree()` explicitly skips `objectName() == "consoleOutput"` | `phase3-console`, `phase4-console-benchmark` | `IMPLEMENTED AND VERIFIED` |
| Specialized delegates preserved | `enhanceTree()` installs only when `itemDelegate()` is null or exact `QStyledItemDelegate` | `phase27` + `Files`/`Players`/`Content` pages | `IMPLEMENTED AND VERIFIED` |
| Reduced motion (`MotionQuality::Off` / `Reduced`) | All Stage 4 animations route through `AnimationEngine` / `MotionController` scopes | `phase27` `MotionQuality::Off` + `phase21` | `IMPLEMENTED AND VERIFIED` |
| Zero duplicate animation frameworks | `ToggleSwitch` raw `QVariantAnimation` fields removed; zero new standalone timers/animators added | Source audit + build | `IMPLEMENTED AND VERIFIED` |
| Separate `endstone-optimizer` repository untouched | No edits outside `C:/Users/crash/source/endstone-manager` | Verified workspace path | `IMPLEMENTED AND VERIFIED` |
| Stage 8 Marketplace/CurseForge deferred | No redesign or removal of `MarketplacePage` / `LeviCataloguePage` performed | Git diff scope check | `DEFERRED TO A LATER STAGE` |
| Stage 5 notification/dialog system deferred | Toast / dialog overhaul not started | Git diff scope check | `DEFERRED TO A LATER STAGE` |
