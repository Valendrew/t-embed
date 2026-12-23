# T-Embed

Firmware for the [LilyGO T-Embed CC1101](https://github.com/Xinyuan-LilyGO/T-Embed-CC1101).

## Apps

[Spotify](firmware/apps/spotify/) is the first app. The board boots straight into it.
Use the dial to control playback, browse playlists and choose where music plays.

Hold the dial for 1.5 seconds from any awake screen to open Apps. Turn and click to select Spotify or Settings. The button goes back. Settings shows battery and Wi-Fi status. Click Timeout to cycle the saved display timeout. USB keeps the display awake.

## Get started

- [Try the desktop simulator](docs/simulator.md) without a board or Spotify account.
- [Set up the board](docs/setup.md) with a USB cable, Wi-Fi and Spotify Premium.

## Development

[Agents companion and local HTTPS relay](agents/) · host prototype, independent of board setup.

[Board code](firmware/main/) · [Apps](firmware/apps/) · [Shared fonts](firmware/ui/fonts/) · [USB tools](tools/)

[MIT license](LICENSE). Fonts retain their own licenses. [Spotify developer terms](https://developer.spotify.com/terms) apply to API use.
Independent project with no affiliation to LilyGO or Spotify.
