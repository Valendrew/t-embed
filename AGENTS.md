# T-Embed development workflow

## Firmware changes
- Run `tools/deploy.sh` once, outside the sandbox. It tests, builds, flashes, verifies all three writes and checks status after reboot. Don't run those steps separately unless one fails.
- On failure, it prints the failed step's output. Fix that before opening other logs.
- Flash the connected T-Embed CC1101 without asking. If none is found, run `tools/deploy.sh --check`, ask me to connect it, then recheck and proceed. If several devices are present, identify the intended board before writing.
- The sandbox may hide USB devices, so check from the host before saying the board is missing.
- Report physical display behavior separately from USB status.

## Other changes
- Run only the tests for the part you changed. Don't build or flash.

## Open work
- Tickets live in `.scratch/open-work/`, starting from `index.md`. Read it when I ask about open work, and update the ticket when its work is finished. Keep it out of Git.
- `.scratch/` also holds everything private: relay keys (`c4`, `d1`) and `os-handoff.md`. Never commit it, and never upload `c4/display.json`.

## Git
- When finished, automatically review the diff, run the credential check, commit, push to `origin/main` (Valendrew/t-embed) and verify the remote commit. Do this once per task.
- Work directly at the monorepo root. Preserve public-specific files.
- This repository is public. Keep planning notes, personal instructions, logs, credentials and build artifacts private.

## Ask first
- Starting playback, granting new Spotify access, erasing setup or installing unrelated firmware.
