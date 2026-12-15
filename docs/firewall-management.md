# Safe Windows & Linux Firewall Management

Endstone Manager never silently disables OS firewalls, runs hidden persistent elevation services, or issues shell commands assembled from unsanitized user text.

## 1. Windows Defender Firewall (`buildWindowsFirewallPlan`)

- Validates narrow UDP inbound ports (`server-port` and optional `server-portv6`) and resolved native server executable path (`server.executable` or `server.runtime`), sanitizing all rule-name segments (`sanitizeRuleSegment()` strips shell metacharacters).
- Generates explicit `netsh.exe` `advfirewall` argument lists scoped strictly to `protocol=UDP`, `dir=in`, `action=allow`, and the exact Manager rule name (`EndstoneManager-<SanitizedName>-<ServerIdPrefix>`).
- Requires explicit user confirmation (`QMessageBox::question`) displaying rule name, UDP ports, and target executable path before invoking `ShellExecuteExW` with verb `"runas"` on `netsh.exe` directly (`SEE_MASK_NOCLOSEPROCESS`, no `cmd.exe` wrapper).
- Exposes reversible cleanup (`Remove Manager rule…`) to delete only Manager-owned firewall rules.

## 2. Linux Guidance (`buildLinuxFirewallGuidance`)

- Does not auto-run privileged firewall mutations on Linux desktops/headless hosts.
- Generates exact copyable `ufw` (`sudo ufw allow <port>/udp`) and `firewalld` (`sudo firewall-cmd --add-port=<port>/udp --permanent && sudo firewall-cmd --reload`) commands for the configured UDP ports.
