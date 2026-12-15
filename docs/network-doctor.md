# Network Doctor Diagnostics Architecture

[`NetworkDoctor`](../src/services/NetworkDoctor.hpp) and [`NetworkDoctorDialog`](../src/ui/pages/NetworkDoctorDialog.hpp) provide unified connectivity preflight checks accessible from `ServerWizard`, `Servers`, `Dashboard`, and `Configuration -> Network`.

## 1. Hosting Modes

- `HostingMode::LocalOnly`: Only checks loopback/local UDP port availability. Never triggers external HTTP public IP detection or router/CGNAT warnings.
- `HostingMode::Lan`: Enumerates non-loopback RFC 1918 LAN IPv4 addresses via `QNetworkInterface`, verifies UDP IPv4/IPv6 port availability against registered servers and OS sockets, and checks Windows/Linux firewall plans.
- `HostingMode::Internet`: Runs all LAN checks plus `NetherNet` advertised `server-public-ip` validation, optional public IPv4 comparison, CGNAT (`100.64.0.0/10`) / double-NAT detection against router WAN IP, and optional DDNS hostname DNS resolution checks (`QHostInfo`).

## 2. Diagnostic Guarantees

- **No Fake Reachability**: A passing local socket bind or DNS lookup never claims remote internet UDP reachability; every internet report explicitly reminds owners to test from an outside connection.
- **Offline vs. Active Conflict Clarity**: Registered offline servers sharing a port report `Warning` (`PotentialOffline` overlap), while running servers or OS-bound UDP ports report an actionable conflict.
- **Showcase Privacy Guard**: During `ENDSTONE_TEST_SCREENSHOTS` automated captures, [`NetworkDoctorDialog`](../src/ui/pages/NetworkDoctorDialog.cpp) substitutes deterministic RFC sample addresses (`192.168.1.25` / `2001:db8::25`) so host ISP prefixes are never captured in screenshots. Interactive runtime diagnostics always display real local interface addresses.
