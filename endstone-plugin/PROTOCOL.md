# Endstone Manager companion protocol v1 & v2

The desktop starts the paired Endstone or LeviLamina server through its existing managed process tree. It supplies a random endpoint suffix, an independent 256-bit key, an instance identifier, and a random launch identifier in the child environment. The native plugin reads the key through OS env APIs and immediately clears that environment variable in the game process.

## Transports & Local Security

- **Windows**: Duplex byte-mode named pipe `\\.\pipe\endstone-manager-<suffix>` with current-user SID DACL and `PIPE_REJECT_REMOTE_CLIENTS`.
- **Linux**: Native `AF_UNIX` `SOCK_STREAM` socket at `$TMPDIR/endstone-manager-<suffix>` (or `/tmp/endstone-manager-<suffix>`) restricted with `chmod 0600` and kernel peer-credential checks (`SO_PEERCRED` `uid == geteuid()`). Unlinked automatically on teardown.

## Encoding, Version Negotiation and Handshake

Every frame starts with an unsigned four-byte big-endian UTF-8 byte length, followed by precisely that many bytes of JSON (1 through 262,144 bytes). Supported protocol versions are `v: 1` (legacy v1) and `v: 2` (v1.2.0 Phase 7 loader-aware negotiation).

1. The desktop sends `hello` (`v: 2`, or `v: 1` for v1 clients) with a freshly generated 64-char lowercase hex `nonce`.
2. The server latches the supported negotiated version (`1` or `2`), replies with `challenge`, its own nonce, and an HMAC-SHA-256 `proof` using transcript prefix `endstone-manager/v1` (for `v: 1`) or `endstone-manager/v2` (for `v: 2`).
3. The desktop verifies that proof and replies with `authenticate` using the same versioned transcript and `client` role.
4. The server verifies the client proof and returns `ready` with `sdk`, `loader` (`"endstone"` or `"levilamina"`), `loaderVersion`, `bdsVersion`, `companionVersion`, and `capabilities`. Unsupported capabilities remain disabled in the UI.

The handshake expires after four seconds without progress. Connected peers keep the link open with `ping` and `pong`. The desktop times out after ten seconds without an authenticated message. The DLL closes peers after fifteen seconds of inactivity. The desktop reconnects with capped exponential backoff and a fresh nonce pair. A new Minecraft process launch rotates its key and endpoint.

## Data and actions

| Type | Payload |
| --- | --- |
| `snapshot` | UTC epoch milliseconds `time`, current and Endstone-reported average TPS, MSPT and tick usage, player count and capacity, observed average ping, and up to 300 online player records. Missing values can be JSON null or omitted when optional. XUIDs remain strings. Slower updates include ban inventory, saved allowlist, loaded plug-in metadata, and publicly declared plugin commands. |
| `event` | Join, quit or kick category in `event`, UTC milliseconds, player identity and name. Opt-in chat events also contain short message text. |
| `request` | Increasing positive integer `id`, enumerated `action`, `target` and `text`. Targets are at most 100 UTF-8 bytes and text at most 512. Only ban requests can include an optional integer `durationHours` up to 8,760. |
| `response` | Matching `id`, Boolean `ok`, and `code`, an empty string on success. |

Supported action names are `message`, `kick`, `ban`, `unban`, `grantOp`, `removeOp`, `broadcast`, `refresh`, `allowAdd`, `allowRemove`, `allowOn`, and `allowOff`. The target for player actions is a stable identity from the current player or ban list. Allowlist additions and removals accept a validated gamertag and use specific documented Bedrock commands. The worker reads the persisted allowlist and leaves writes to Bedrock.

Requests are limited to 32 queued commands and two executions per server tick. Important response queue overflow closes the link. Snapshots are replaceable and events have a finite queue. Old IDs are rejected across reconnects within the same launch. Typical error codes are `duplicate`, `busy`, `invalid_request`, `player_offline`, `invalid_gamertag`, `command_rejected` and `verification_failed`. Malformed envelopes, invalid proofs, mismatched sessions, and invalid sizes close the connection. Timeouts and disconnects after a request was sent leave the outcome unknown. The desktop records that outcome and leaves any new attempt to the operator.
