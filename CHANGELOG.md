# Changelog

## v1.15.0

- Added local Claude Code on Linux and Windows. Open the Claude tab or launch with `--claude`, sign in through the CLI, and resume conversations in their project folders. Linux keeps open conversations running while you switch.
- NeuralDeck now renews open CloudCLI logins every 12 hours or sooner for short-lived tokens. It stores replacement tokens encrypted and retries after a failed request. Linux terminals use the renewed login when reconnecting.
- The Freebuff scrollbar now tracks the position of the scroll thumb drawn by the CLI.

## v1.14.0

- Added local Freebuff terminals on Linux and Windows. Launch with `--freebuff`, sign in through the CLI, switch providers with F8 and resume a conversation in its saved project directory.
- On Linux, F5 refreshes the session list and redraws the active CloudCLI Codex terminal. Regression coverage checks that redraw leaves the other sessions alone.
- Updated the Punk Anarchy theme artwork, styling and bundled font.
