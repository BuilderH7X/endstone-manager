# NetherNet Configuration & Remediation Guide

Bedrock Dedicated Server (`>= 1.21.50`) supports `transport=nethernet` alongside classic `transport=raknet`.

## 1. Real-World Failure Pattern Handled

During live external-player testing prior to v1.2.0, local connections succeeded while external Bedrock clients timed out until `server-public-ip` was explicitly set to the host's literal public IPv4 address.

[`NetworkDoctor`](../src/services/NetworkDoctor.cpp) detects and prevents three common misconfigurations:

1. **Missing `server-public-ip` in Internet NetherNet Mode**: Flags a `Warning` in `HostingMode::Internet` when `transport=nethernet` and `server-public-ip` is blank, and offers one-click reviewed remediation (`buildNetherNetRecommendation()`).
2. **Hostname in Literal IP Field**: Rejects DDNS hostnames such as `yourname.duckdns.org` inside `server-public-ip` (`content::isValidLiteralIp()`), because BDS expects a numeric literal IPv4 or IPv6 address.
3. **Confusing `server-ip` with `server-public-ip`**: Keeps local interface binding (`server-ip`) empty unless specifically binding one adapter, avoiding accidental local bind failures when entering a public WAN address.

## 2. Safe Atomic Updates

Applying the NetherNet recommendation in `NetworkDoctorDialog` previews the exact `transport`, `server-public-ip`, and `server-udp-ports` keys, calls `content::patchProperties()` to preserve comments and unknown properties, and commits through `content::commitConfig()`.
