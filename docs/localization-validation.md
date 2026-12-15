# 12-Language Localization Validation (`src/ui/Language.cpp` & `resources/interface-translations.json`)

## 1. Supported Languages (`interfaceLanguages()`)

1. English (`en` — source template)
2. Arabic (`ar` — RTL layout verified via `v1.2.0-rtl-arabic.png`)
3. French (`fr`)
4. German (`de`)
5. Spanish (`es`)
6. Italian (`it`)
7. Brazilian Portuguese (`pt_BR`)
8. Russian (`ru`)
9. Japanese (`ja`)
10. Korean (`ko`)
11. Simplified Chinese (`zh_CN`)
12. Traditional Chinese (`zh_TW`)

## 2. Phase 9 Improvements & Verification

- **Expanded Translator Context Scope (`InterfaceTranslator::translate()`)**: Authorized all modern v1.2.0 UI workspaces and Phase 9 services (`Dashboard`, `Servers`, `ConsolePage`, `PlayersPage`, `PerformanceWorkspace`, `ServerPerformance`, `OptimizationPage`, `WorldPreparation`, `WorldsWorkspace`, `ContentPage`, `ContentWorkspace`, `Marketplace`, `MarketplaceSecurity`, `MarketplaceProviders`, `ContentProvenance`, `DependencyGraph`, `ConfigSchema`, `ConfigurationWorkspace`, `ConfigurationPage`, `GamerulesPage`, `NetworkDoctor`, `NetworkDoctorDialog`, `ServerWizard`, `UpdateCenter`, `LoaderMigration`, `DiagnosticsCenter`, `CompanionSettings`, `Settings`, `WorldDatabase`).
- **Synchronized 87-Key Catalog**: Expanded every non-English locale in `resources/interface-translations.json` to an identical 87-key baseline spanning Navigation, Marketplace, Content cards, Configuration, Server Wizard, Network Doctor, Performance, Players, Update Center, and Controls.
- **Automated Validation (`interface-translations` + `phase17-advanced-management`)**:
  - Verifies non-empty loading for all 12 locales, presence of required Phase 1–9 navigation & feature keys across all 11 translated locales, and exact `%1`/`%2` positional placeholder parity between source strings and translations.
- **Linux Layout & Clipping Polish**: Shortened Add-ons/Plugins toolbar `Rollback` button label (retaining full tooltip) and constrained `PageHeader` server context badges (`maximumWidth=280`, elided at 36 chars with tooltip) to prevent right-edge clipping at `1080 px` under Linux font metrics.
