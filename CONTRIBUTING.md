# Contributing to Endstone Manager

1. Open an issue for a bug or feature. Include the Windows version and Qt kit for build or UI issues.
2. Fork the repository and branch from the default branch. Keep the change focused on one issue or feature.
3. Follow the [README build instructions](README.md#build-on-windows). Run the smoke test and exercise the relevant UI locally.
4. Open a pull request with the change, verification steps, and a screenshot or short recording for visible UI changes.

Use C++20 and Qt 6 Widgets. Follow the surrounding code and the repository's EditorConfig settings. Keep server logic independent of widgets. For Endstone integration changes, link to the upstream documentation or source for the APIs you use.

Publish each completed phase as its own GitHub commit after its build and tests pass.
