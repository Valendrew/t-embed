# Agents

The companion runs on Linux with Node 24.23 and OpenSSL. It uses a focused fork of
[Agent Buddy 0.19.0](https://github.com/DanWahlin/agent-buddy/tree/36253c4e666378804e91196f2a32dcccb29bc3f1/daemon/src)
under its [MIT license](buddy/LICENSE). The fork retains session, attention and subagent
logic from the coordinator and adapts the Claude and Codex hook mappings.
It replaces the single character completion pulse with per-session turn results.

## Try it locally

From the repository root, run

```sh
cd agents
npm ci --ignore-scripts
npm test
npm start
```

The test suite uses synthetic events. The local demo starts the companion, a loopback
HTTPS Worker and temporary D1 via Miniflare. Copy the printed socket path to a
second terminal in the same directory and try

```sh
socket=/tmp/agents-REPLACE/events.sock
printf '%s\n' '{"session_id":"sample","hook_event_name":"UserPromptSubmit"}' | node hook.mjs codex "$socket"
printf '%s\n' '{"session_id":"sample","hook_event_name":"PermissionRequest"}' | node hook.mjs codex "$socket"
printf '%s\n' '{"session_id":"sample","hook_event_name":"Stop"}' | node hook.mjs codex "$socket"
```

The first terminal displays changes read back from D1. Ctrl-C stops the demo.
It creates fresh keys, a local TLS certificate and a private socket directory per run.
It does not install hooks, modify agent settings, contact Cloudflare or touch the board.

## Real hook contract

For a temporary test session, use a command hook running the absolute paths for
`node hook.mjs codex SOCKET` or `node hook.mjs claude SOCKET`. Quote each path.
The hook reads native JSON on stdin. Register UserPromptSubmit, PreToolUse,
PostToolUse, PermissionRequest, Stop, Interrupt, SessionEnd, SubagentStart and
SubagentStop. For Claude also register SessionStart for the model, plus Notification, Elicitation, PostToolUseFailure
and StopFailure. Review Codex hooks with `/hooks` before use. Remove temporary
entries after testing because the socket changes on restart.

The private socket carries lifecycle fields and short display metadata. Native hook stdin
may contain private data. Never log it. The hook returns no decisions. No transcripts
are opened. The companion assigns random aliases that last until a session expires
or the process restarts. A finished turn remains visible for 60 seconds even if
the CLI closes immediately. Activity expires after 10 minutes without an event,
and attention and subagent leases last 30 minutes. Silence can mean a long-running
tool. Only explicit events signal attention.

## Session labels

The cloud companion reads Codex names from the local session_index.jsonl in CODEX_HOME
(default ~/.codex). It checks for changes on each publish, including heartbeats.
Claude Code supplies custom titles through session_title on supported hooks. Use
/rename or --name if a generated title is unavailable. Unnamed sessions get a
number for the life of the companion. Neither prompts nor transcript files are
used to infer titles. The project is the nearest Git root folder or a working
folder when available. Model information depends on the client and hook.
Elapsed time measures activity since the first observed event, including waits.

The list shows three sessions at a time. A selected long title scrolls.
Details show the project, title, status, elapsed minutes and optional model.
The local preview keeps anonymous rows.

## Relay contract

- One writer can PUT /v1/state/agents with a millisecond send time and up to 16
  sessions, ordered by attention first. Each row has id, agent and state.
  Cloud rows also carry an authenticated, encrypted box. The companion uses
  AES-256-GCM with a random 12-byte nonce per row and a 16-byte tag, binding
  the public fields as associated data. Title, project and model are capped at
  96, 40 and 32 UTF-8 bytes. The entire snapshot is limited to 6 KiB.
- A separate reader can GET /v1/state. Check the source status before displaying
  rows. Unknown means no snapshot yet. Stale means 90 seconds since server receipt.
  An unreachable relay is a separate client error. None of these proves shutdown.
- The companion coalesces changes, sends a heartbeat every 30 seconds and retries
  the latest snapshot with bounded backoff. The Worker rejects duplicates, older
  timestamps, clock skew over 30 seconds and writes less than 200 ms apart.
- DB is the D1 binding initialized by schema.sql. READER and WRITER are independent
  32-byte random secrets encoded as lowercase hex. Only deployment and the local test harness need
  both. TLS terminates at the Worker. It can read the anonymous statuses.

## Cloudflare relay

The computer and board each need outbound HTTPS. They can use different
networks. No incoming port is needed. The computer must run the companion
and have hooks configured. This setup does not install global hooks.

From the repository root with Node 24 and Wrangler 4.173 installed, use a
Cloudflare account with Workers Scripts and D1 write access. Verify that
the Worker name is unused in your account before the first deployment.
The following commands create live resources. Supply the returned database
UUID and the exact deployed hostname without a scheme or path.

```sh
wrangler d1 create t-embed-agents --location weur
node agents/cloud.mjs init DATABASE_UUID
wrangler d1 execute t-embed-agents --config .scratch/c4/wrangler.json --remote --file agents/schema.sql --yes
wrangler deploy --config .scratch/c4/wrangler.json --secrets-file .scratch/c4/secrets.json
node agents/cloud.mjs bind t-embed-agents.YOUR-SUBDOMAIN.workers.dev
node agents/cloud.mjs keygen
node agents/cloud.mjs start
```

Run keygen only once. To upgrade an existing installation, retain its database,
roles and config. Update the Worker and firmware, run keygen, restart the updated
companion and pair over USB again. Keep display.json off Cloudflare.

With the companion running, connect the configured board over USB and run
`node agents/cloud.mjs pair` in a second terminal. The board saves the reader
only after a live HTTPS read. Then USB can be unplugged. Use the socket printed
by the companion for hooks. It stays at the same path between starts.
Stop the companion with Ctrl-C. The last snapshot becomes stale after 90 seconds.

- The Worker stores one latest snapshot. Worker observability and preview URLs
  are disabled. The provider can still see connection metadata and aliases.
  Authenticated reads and writes have separate limits of 120 requests per minute
  per Cloudflare location. These limits protect D1, not the Worker request quota.
- Keep `.scratch/c4` private. The companion reads writer.json and display.json.
  USB pairing sends the hostname, read token and display key to the board.
  Both secrets are in unencrypted NVS, separate from Spotify and Wi-Fi.
  A lost board requires rotating READER on Cloudflare and replacing the
  display key locally before restarting the companion.
  Update the local secret and reader files before pairing a replacement.
- `node agents/cloud.mjs forget` removes the saved reader over USB. It does
  not revoke the server token. The LAN preview temporarily overrides a saved
  cloud pairing and restores it on cleanup or reboot.

## Preview on a T-Embed

Use a configured board on the same trusted Wi-Fi as the computer. Connect USB for
pairing. From this directory after installing dependencies, run the following
with the computer's private Wi-Fi IPv4 address in place of the example.

```sh
node board.mjs 192.168.1.20 --demo
```

Hold the dial for 1.5 seconds and choose Agents. Click for sessions, turn to
select one, click for details and use the button to go back. The demo sends
three synthetic Codex sessions. The finished one expires after a minute.
Omit `--demo` for the private hook socket described above. Use `--check` for a
single synthetic session, a USB read confirmation and automatic cleanup.

The preview binds TCP 8443 only on that address. It exposes one authenticated
GET route. The writer and database stay on loopback. A fresh one-day TLS
certificate and a separate read token are provisioned over USB into board RAM.
After the initial check, only the foreground Agents screen polls over Wi-Fi,
every two seconds with sessions or ten seconds when idle. USB can be unplugged
while the board stays powered. Reconnect before Ctrl-C to clear the pairing,
or reboot to forget it. Restart and pair again after a host address change.
This local preview does not support roaming across networks.
