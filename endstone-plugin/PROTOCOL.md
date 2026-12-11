# Endstone Manager companion protocol v1

The Windows desktop starts the Endstone server through its existing managed process tree. It supplies a random pipe name suffix, an independent 256-bit key, an instance identifier, and a random launch identifier in the child environment. The DLL reads the key through Win32 and clears that environment variable in the game process. The launcher and same-user processes with equivalent access are within the local trust boundary. The key never appears in command arguments, saved settings, or application logs.

The DLL opens a duplex byte-mode named pipe, `\\.\pipe\endstone-manager-<suffix>`, with the current user SID in the DACL and `PIPE_REJECT_REMOTE_CLIENTS`. The transport relies on Windows pipe access controls for local confidentiality. The server schedules game API work on Endstone’s tick thread and serializes messages on its IPC worker.

## Encoding and handshake

Every frame starts with an unsigned four-byte big-endian UTF-8 byte length, followed by precisely that many bytes of JSON. Frames must contain 1 through 262,144 bytes. A stream can split a frame across reads or carry multiple frames in one read. Every message contains an object with `v` set to 1, `type` set to its message name, and the provisioned `server` and `session` strings. The server includes an increasing positive integer `seq`, starting at 1 on each connection.

1. The desktop sends `hello` with a freshly generated lowercase hex `nonce` of 64 characters.
2. The DLL replies with `challenge`, its own nonce, and a lowercase hex HMAC-SHA-256 `proof`. The HMAC key is the 64 ASCII characters of the provisioned secret. Its input is the UTF-8 concatenation of `endstone-manager/v1`, `server` (the peer role), provisioned server ID, provisioned session ID, client nonce and server nonce. One zero byte separates each field.
3. The desktop verifies that proof and replies with `authenticate` using the same construction with the `client` role.
4. The DLL verifies the client proof and returns `ready` with `sdk` and a list of `capabilities`. Only then are administrative requests and telemetry accepted. Unsupported capabilities remain disabled in the UI.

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
