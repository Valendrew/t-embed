# Agents local prototype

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
SubagentStop. Claude also supports Notification, Elicitation, PostToolUseFailure
and StopFailure. Review Codex hooks with `/hooks` before use. Remove temporary
entries after testing because the socket changes on restart.

Only lifecycle fields are forwarded over the private local socket. Native hook stdin
may contain private data. Never log it. The hook returns no decisions. No transcripts
are opened. The companion assigns random aliases that last until a session expires
or the process restarts. A finished turn remains visible for 60 seconds even if
the CLI closes immediately. Activity expires after 10 minutes without an event,
and attention and subagent leases last 30 minutes. Silence can mean a long-running
tool. Only explicit events signal attention.

## Relay contract

- One writer can PUT /v1/state/agents with a millisecond send time and up to 16
  sessions, ordered by attention first. Each row has only id, agent and state.
- A separate reader can GET /v1/state. Check the source status before displaying
  rows. Unknown means no snapshot yet. Stale means 90 seconds since server receipt.
  An unreachable relay is a separate client error. None of these proves shutdown.
- The companion coalesces changes, sends a heartbeat every 30 seconds and retries
  the latest snapshot with bounded backoff. The Worker rejects duplicates, older
  timestamps, clock skew over 30 seconds and writes less than 200 ms apart.
- DB is the D1 binding initialized by schema.sql. READER and WRITER are independent
  32-byte random secrets encoded as lowercase hex. Only the local harness needs
  both. TLS terminates at the Worker. It can read the anonymous statuses.

This is a local integration target. Public deployment still needs separate secret
provisioning, edge request limits, log review and on-device credential handling.
