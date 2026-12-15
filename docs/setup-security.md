# Server Setup & Network Security Model

Phase 5 security invariants audited across [`ServerWizard`](../src/ui/pages/ServerWizard.cpp), [`NetworkDoctor`](../src/services/NetworkDoctor.cpp), [`NetworkDoctorDialog`](../src/ui/pages/NetworkDoctorDialog.cpp), and [`Servers`](../src/ui/pages/Servers.cpp):

1. **Authentication Safety (`online-mode`)**: Xbox Live / Microsoft authentication (`online-mode=true`) remains the safe default across all quick setup presets (`survival`, `creative`, `private`, `low`, `addon`). `NetworkDoctor` warns explicitly if `online-mode=false` is enabled and clarifies that Microsoft account authentication failures are not firewall failures.
2. **Command-Injection Prevention**: `applyWindowsFirewallPlanElevated()` invokes `netsh.exe` directly via `ShellExecuteExW` (`"runas"`) without `cmd.exe` or PowerShell string interpolation, and `sanitizeRuleSegment()` removes non-alphanumeric/`-`/`_`/`.` characters.
3. **Secret Storage & Redaction**:
   - DuckDNS tokens are protected via Windows DPAPI (`CryptProtectData` with `CRYPTPROTECT_UI_FORBIDDEN`) or Linux owner-only `0600` file permissions and are never written to `server.properties`.
   - `redactNetworkSecrets()` replaces token substrings and `token=...` query parameters before diagnostic clipboard copies or error messages.
   - Duplicating server entries scrubs sensitive environment variables (`TOKEN`, `SECRET`, `PASSWORD`, `KEY`, `ENDSTONE_MANAGER_`, `DDNS_`) and clears copied host addresses.
4. **No Fake External Verification**: Localhost socket probes (`bind` check), `QHostInfo` DNS lookups, and mock-HTTP DuckDNS unit tests verify host configuration logic accurately while leaving remote internet play verification clearly scoped to an outside physical client.
5. **Async Lifetime Safety**: `fetchPublicIpAsync()`, `updateDuckDnsAsync()`, and `QHostInfo::lookupHost()` guard caller contexts with `QPointer<QObject>` so closing dialogs mid-flight never triggers dangling-pointer callbacks.
