# T-Embed

Firmware for the [LilyGO T-Embed CC1101](https://github.com/Xinyuan-LilyGO/T-Embed-CC1101).

## Apps

[Spotify](firmware/apps/spotify/) is the first app. The board boots straight into it.
Use the dial to control playback, browse playlists and choose where music plays.

Hold the dial for 1.5 seconds from any awake screen to open Apps. Turn and click to select Spotify, Settings, Agents or Systems. The button goes back. Settings shows battery and Wi-Fi status. The bars at the top right show Wi-Fi signal, and a cross means Wi-Fi itself is down. Click Timeout to cycle the saved display timeout. USB keeps the display awake.

[Agents](agents/) shows Codex and Claude Code activity over Wi-Fi. The cloud companion encrypts conversation titles, project labels, models and elapsed times for the board. Click the dial for sessions, turn to highlight one and click for details. The button goes back. Use the local preview or a private Cloudflare Worker and D1 relay across networks.

![Agents summary](docs/agents.png) ![Individual sessions](docs/sessions.png)

[Systems](systems/) shows live PC and Raspberry Pi metrics and the vinted-bot heartbeat using the existing cloud pairing. Turn to select a machine and click for details.

![Systems overview](docs/systems.png)

## Get started

- [Try the desktop simulator](docs/simulator.md) without a board or Spotify account.
- [Set up the board](docs/setup.md) with a USB cable, Wi-Fi and Spotify Premium.

## Development

[Agents companion and HTTPS relay](agents/) · [Board reader](firmware/apps/agents/)

[Board code](firmware/main/) · [Apps](firmware/apps/) · [Shared fonts](firmware/ui/fonts/) · [USB tools](tools/)

[MIT license](LICENSE). Fonts retain their own licenses. [Spotify developer terms](https://developer.spotify.com/terms) apply to API use.
Independent project with no affiliation to LilyGO or Spotify.
