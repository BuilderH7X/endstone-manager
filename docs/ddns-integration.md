# Opt-In Public IP Discovery, CGNAT & DDNS Integration

All external network lookups and DDNS updates in [`NetworkDoctor`](../src/services/NetworkDoctor.cpp) are strictly opt-in and asynchronous with `QPointer` object-lifetime guards.

## 1. Public IP Lookup & CGNAT Detection

- `fetchPublicIpAsync()` queries HTTPS public IP discovery (`https://api.ipify.org`, overridable for deterministic local tests via `endpointOverride`) only when explicitly triggered by the user (`Detect public IP`).
- `isCgnatIpv4()` identifies shared carrier-grade NAT space (`100.64.0.0/10`) and compares optional Router WAN IPv4 against discovered Public IPv4 to warn users about CGNAT / double NAT before troubleshooting router port forwarding.

## 2. DuckDNS Support & Credential Safety

- `isValidDuckDnsSubdomain()` and `normalizeDuckDnsDomain()` validate strict DNS labels (`yourname` / `yourname.duckdns.org`) and reject path/query injection characters.
- `updateDuckDnsAsync()` sends explicit opt-in HTTPS requests (`https://www.duckdns.org/update?...`) using `QNetworkAccessManager` (`endpointOverride` tested via local HTTP mock server in `phase13-setup-network`).
- Tokens are stored only inside per-server local config files using Windows DPAPI (`CryptProtectData` resolved dynamically via `QLibrary("Crypt32")`) or restrictive `0600` POSIX permissions on Linux, never logged or copied by `redactNetworkSecrets()`.
- `Servers.cpp` duplicate flows explicitly scrub keys matching `TOKEN`, `SECRET`, `PASSWORD`, `KEY`, `ENDSTONE_MANAGER_`, or `DDNS_` and clear copied remote server addresses.
