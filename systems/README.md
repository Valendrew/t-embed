# Systems

Hold the dial for 1.5 seconds and choose Systems. Turn to select the PC or Pi.
Click for details, turn to compare machines and press the side button to go back.
The simulator uses sample data. The board uses the existing cloud [Agents](../agents/)
reader and polls every 15 seconds while this screen is awake.

The overview shows CPU use, RAM use, CPU temperature in Celsius and report age.
Boot marks uptime under five minutes. Details show uptime, available space on
the root filesystem and average traffic on physical interfaces since the last
sample. The PC adds battery and charging. Pi power flags distinguish current
undervoltage or throttling from events since boot. Missing readings show dashes
or Unknown. A shutdown report is best effort when systemd stops the machine.
After 90 seconds of silence the display hides old readings and marks them stale.
Wi-Fi and relay failures have their own messages.

The bot indicator uses only the vinted-bot container's configured heartbeat.
Healthy means that check passed. It cannot confirm delivery of individual alerts.
The Pi timer runs a fixed Docker inspection every 30 seconds. Only the result
is shared locally with the unprivileged collector. After 65 seconds without
a new result it becomes unknown.

## Setup

Use the existing Worker configuration and D1 binding. Apply agents/systems.sql
with Wrangler D1 execute, add PC_WRITER and PI_WRITER as Worker secrets and
deploy agents/worker.js retaining all existing secrets. Use independent random
32-byte lowercase hex keys for each writer. Keep the existing Agents reader
and writer unchanged. Each host sends only its own metrics via HTTPS PUT to
/v1/systems/pc or /v1/systems/pi every 30 seconds. The reader uses GET
/v1/systems. Keep clocks synchronized within 30 seconds. D1 stores only the most
recent report for each host. Cloudflare can read numeric metrics and status flags.

On each Linux host create a private JSON file with fields `host` (the bare
workers.dev hostname), `machine` (pc or pi) and `key` (only that host's writer).
Use mode 0600. Python 3.9+ requires no additional packages.

- PC user installation uses ~/.config/t-embed-systems/pc.json and
  ~/.local/share/t-embed-systems/collector.py. Copy t-embed-pc.service to
  ~/.config/systemd/user/ and run `systemctl --user daemon-reload` then
  `systemctl --user enable --now t-embed-pc.service`. It starts at login.
- Pi system installation uses /etc/t-embed-systems/pi.json and
  /usr/local/lib/t-embed-systems/collector.py. Install t-embed-pi.service and
  both t-embed-bot units in /etc/systemd/system as root. Run
  `systemctl daemon-reload` then `systemctl enable --now t-embed-pi.service`
  as root. The collector uses systemd credentials and a dynamic user.
  The timer needs Docker and the power reading needs vcgencmd.

Stop and disable the corresponding service to suspend collection. The last
record stays in D1 until replaced or deleted.
