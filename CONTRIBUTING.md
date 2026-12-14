# Contributing to Endstone Manager

1. Open an issue for a bug or feature. Include the Windows version and Qt kit for build or UI issues.
2. Fork the repository and branch from the default branch. Keep the change focused on one issue or feature.
3. Follow the [build instructions](docs/building-from-source.md). Run the smoke test and exercise the relevant UI locally.
4. Open a pull request with the change, verification steps, and a screenshot or short recording for visible UI changes.

Use C++20 and Qt 6 Widgets. Follow the surrounding code and the repository's EditorConfig settings. Keep server logic independent of widgets. For Endstone integration changes, link to the upstream documentation or source for the APIs you use.

Keep feature commits reviewable. Include the exact runtime, platform and workload for performance claims. Keep proprietary runtime files, private worlds and authentication material outside version control. Use isolated test instances for runtime integration. [Surprise Update validation checklist](docs/surprise-update-checklist.md)
