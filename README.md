# NeuralDeck

NeuralDeck brings Codex, Claude Code, Hermes, Freebuff and GitHub Copilot together in one desktop terminal. Linux also supports Google Gemini through Antigravity CLI. Switch between live sessions, resume past conversations or open Bash on your CloudCLI server. The client runs on Linux and Windows without Python.

On Linux, choose **Local**, **SSH** or **CloudCLI** from the Codex connection menu. Windows uses CloudCLI for Codex.

On Linux and Windows you can also run [Claude Code](#claude-code), [local Hermes](#local-hermes), [Freebuff](#local-freebuff) or [GitHub Copilot](#github-copilot) without a CloudCLI account. On Linux, [Google Gemini](#google-gemini) runs locally or over SSH through Antigravity CLI.

[Browse the theme gallery](THEMES.md)

## Upgrading from CloudCodex

Close the old app first. The Linux AppImage imports the previous configuration on first launch. For an extracted Linux or Windows package, copy your existing `config.json` into the new NeuralDeck folder on the same machine. Keep your existing Linux credentials key in place during the upgrade.

## Download

Choose one package from the [latest release](https://github.com/NeonLightning/NeuralDeck/releases/latest). The [theme gallery](THEMES.md) shows all 27 themes in the current source tree, including [Shadowrun](themes/Shadowrun.png). Packages include previews and fonts.

| Platform | Package | When to choose it |
| --- | --- | --- |
| Linux x86-64 | [NeuralDeck-x86_64.AppImage](https://github.com/NeonLightning/NeuralDeck/releases/latest/download/NeuralDeck-x86_64.AppImage) | Single executable for current Linux desktops. See [AppImage instructions](#linux-appimage). |
| Linux x86-64 | `NeuralDeck-linux-x86_64-compact.tar.xz` | Smaller download with GTK 3 and VTE included. Requires compatible system libraries, including ICU 78, GLib, Pango, Cairo and GnuTLS. |
| Linux x86-64 | `NeuralDeck-linux-x86_64.tar.gz` | Bundles more libraries. Try this if the compact build reports a missing library. |
| Windows x64 | `NeuralDeck-windows-x64.7z` | Native Windows client using Win32 and libvterm. |

The two Linux tar archives were tested on CachyOS. Both need a compatible glibc, GNU tar at `/usr/bin/tar`, zstd, and permission to run programs from `/tmp`. The unsigned Windows build was tested under Wine with a simulated server. Native Windows testing is still pending.

## Linux AppImage

The x86-64 AppImage bundles the themes, fonts, GTK 3 and VTE. It targets current CachyOS and Bazzite desktops with glibc 2.41 or newer. Tested on CachyOS and in a Fedora 44 container. Direct Bazzite testing is still pending. Run these commands in the folder where you saved the download.

```sh
chmod +x NeuralDeck-x86_64.AppImage
./NeuralDeck-x86_64.AppImage
```

If FUSE is unavailable, run `./NeuralDeck-x86_64.AppImage --appimage-extract-and-run`. In Bazzite, you can also use [Gear Lever](https://docs.bazzite.gg/Installing_and_Managing_Software/AppImage/) for desktop integration.

Sign in on first launch. The AppImage stores settings separately from the extracted packages in `$XDG_CONFIG_HOME/neuraldeck/config.json` (normally `~/.config/neuraldeck/config.json`). To upgrade, close the app and replace the AppImage. Keep the login key on the same machine.

## Get started with the archives

1. Extract the entire archive into a private folder you can write to. Keep `themes/` and `config.json` beside the executable.
2. Run `./neuraldeck` on Linux or double-click `neuraldeck.exe` on Windows.
3. Choose your connection. Right-click **Codex** on Linux or click the active **Codex** tab on Windows to change it later.
4. Open a saved session from the sidebar or choose **New Codex**.

### Switching accounts on Linux

Click a provider button to return to its terminal. **Right-click the button** to choose an account, sign in, or open **Close connection**. Press **F8** to cycle through open terminals, including other accounts for the same provider.

| Right-click | Choose |
| --- | --- |
| **Codex** | Local Codex, a saved CloudCLI login, or **CloudCLI logins…** to add one |
| **SSH** | An open terminal, **Saved SSH logins** → host → agent, or **New SSH connection…** |
| **Gemini** or **Copilot** | A profile or **Add or sign in…** |
| **Hermes** | **Profiles and sign-in…** |
| **Claude** | **New Claude session** or **Sign in with Claude…** |
| **Freebuff** | **New Freebuff session** or **Sign in with Freebuff…** |

To keep work and personal CLI history separate, choose **Add or sign in… → + Add another account**, enter a label, and select **Browser sign-in**. Gemini also offers **Manual sign-in** and Copilot offers **Device code**. Choose **Default** to use your existing CLI configuration. Named profiles keep separate CLI settings and history, but the browser and system credential store can still share accounts. Check the identity shown by the CLI.

### Direct SSH on Linux

Select **SSH** on the sign-in screen or toolbar. Choose **Login shell**, **Codex**, **Hermes**, **GitHub Copilot** or **Gemini (Antigravity)**, enter a host or SSH alias and choose **Connect**. The login shell works without an AI agent. Each remote agent needs its own CLI and account on the server. NeuralDeck checks the remote PATH and `~/.local/bin`.

Choose **New SSH login** and enter a destination and optional port. **Connect** remembers the login. To save a password, select **Use SSH password instead of keys** and type it into the masked field. Select an entry under **Saved SSH logins** to reuse it with any remote agent or shell. **Forget** removes the selected login from storage without disconnecting an open terminal.

Passwords match the exact destination and port. Use explicit usernames for different accounts on the same server. Editing the destination or port clears the password field. Clearing the field and connecting removes the stored password and restores terminal prompts, including keyboard-interactive authentication. Password mode disables public-key authentication and SSH agent use for the destination. Saved passwords require standard SSH password authentication. If the server offers only public keys, it cannot accept a password. OpenSSH still checks host keys. From the command line, add **--ssh-password** after **--ssh HOST** to use the matching saved password or prompt.

Click **SSH** to resume the last open SSH terminal. If none is open, the connection picker appears. Right-click **SSH** and choose **New SSH connection…** to open the picker at any time.

**Disconnect** in the bottom bar closes the active connection and returns to the last live tab. To close a background connection, right-click its provider and choose **Close connection**. Saved logins stay available. A failed connection can be dismissed without confirmation.

**Shell** opens the server’s login shell alongside the active SSH agent. Use **F8** to cycle through open SSH terminals and local providers. OpenSSH handles authentication for each connection. The remote Hermes and Copilot session lists use Python 3 and SQLite on the server to read the active profile’s history.

```sh
./neuraldeck --ssh myserver --ssh-app shell
./neuraldeck --ssh myserver --ssh-app hermes
./neuraldeck --ssh myserver --ssh-app copilot
./neuraldeck --ssh myserver --ssh-app gemini
```

### Codex connections

- **Local** (Linux) runs Codex CLI on your computer. Install `codex` on PATH or in `~/.local/bin`, or set `NEURALDECK_CODEX_EXE` to the absolute executable path. Select a starting folder or leave it blank for home. You can also run `./neuraldeck --local --project /absolute/path`.
- **SSH** (Linux) runs Codex CLI on a remote Unix host. Enter an OpenSSH alias or `user@host` and optionally a port. You can also run `./neuraldeck --ssh user@host --port 2222`. The remote shell needs `codex` on PATH or in `~/.local/bin`. OpenSSH handles host checks and authentication in the terminal. Image paste is unavailable over SSH.
- **CloudCLI** uses a server running CloudCLI with Codex installed and signed in. Enter the server URL, username and password. Use HTTPS for remote connections. This mode also offers **Bash**.

Local and SSH use the Codex CLI account on the selected machine. Complete sign-in there and choose **New Codex** if the login command exits. The sidebar shows up to 1,000 sessions. Use `/resume` inside Codex for conversations missing from the list.

On SSH hosts with Python 3.8+ and SQLite, NeuralDeck uses Codex thread activity to show recent conversations first. If the same remote user runs CloudCLI with its default database, NeuralDeck reads CloudCLI’s saved names and activity times, skips archived and superseded versions, and resumes the current Codex thread. The sidebar highlights sessions opened from the list by ID. Distinct conversations with the same name show a short ID alongside their local time.

Right-click a **Codex SSH** session and choose **Rename session** to save the name in the remote Codex index, the thread name field where supported, and the matching CloudCLI session. On hosts without Python, SSH can still read the Codex name index, but renaming requires Python 3.8+ with SQLite and write access to the metadata.

On Linux, right-click a local or SSH Codex conversation to archive it or permanently delete it. Choose **View archived sessions** to find and restore archived conversations. These actions require a Codex CLI version that supports them. For SSH connections, **Remove from list** hides a conversation in NeuralDeck and **Restore removed SSH sessions** brings it back.

New Codex and Bash sessions start in the CloudCLI server’s working directory by default. To choose a different folder, enter an absolute path on the server such as `/srv/projects/example` under **Settings → Starting directory** and select **Save**. Clear the field and save to restore the server default. Existing sessions keep their own directories.

**Before reopening a session**, let any running task finish. Reopening the saved conversation starts a fresh Codex process and can interrupt work in the previous one.

<table>
  <tr>
    <td width="50%" align="center">
      <strong>Cereal Killer</strong><br>
      <a href="themes/Cereal%20Killer.png"><img src="themes/Cereal%20Killer.png" width="675" alt="Cereal Killer theme preview"></a>
    </td>
    <td width="50%" align="center">
      <strong>Terminal 80</strong><br>
      <a href="themes/Terminal%2080.png"><img src="themes/Terminal%2080.png" width="675" alt="Terminal 80 theme preview"></a>
    </td>
  </tr>
</table>

## Google Gemini

On Linux, install [Google Antigravity CLI](https://antigravity.google/docs/cli/) separately. NeuralDeck looks for `agy` on PATH or in `~/.local/bin`. You can also set `NEURALDECK_AGY_EXE` to its absolute path. Restart NeuralDeck after installing the CLI.

1. Choose **Gemini** on the sign-in screen, or launch with `neuraldeck --gemini`.
2. Choose **Sign in with Google in browser** and complete sign-in. If the terminal is already open, right-click **Gemini** to see account options.
3. After sign-in exits, choose **New Gemini**. Use `/model` to select a model and `/logout` to sign out. Antigravity manages your Google credentials.

For a remote session, install `agy` on the server, choose **SSH → Gemini (Antigravity)** and sign in there. The sidebar uses the server’s conversation history. Local path overrides apply only to local sessions.

The sidebar lists conversations from `agy conversations list` and refreshes every five seconds while visible. Select a conversation to resume it. New local sessions start in your home folder unless you set `NEURALDECK_GEMINI_DIR` to an absolute directory. This integration was tested with Antigravity CLI 1.6.1.

On Linux, open the **Gemini** or **Copilot** menu and choose **Add or sign in…** to create a named local profile. Each profile has its own CLI settings and conversation history. Use the provider menu to switch between open profiles.

## GitHub Copilot

Install GitHub Copilot CLI separately. NeuralDeck looks for `copilot` on PATH or in `~/.local/bin` on Linux. Windows needs a native `copilot.exe` on PATH or at the path specified by `NEURALDECK_COPILOT_EXE`. Restart NeuralDeck after installing it.

1. Choose **Copilot** on the sign-in screen or launch with `--copilot`. Right-click **Copilot** on Linux or click the active Copilot tab on Windows for account options.
2. Use your current GitHub account or choose browser sign-in and authorize in your default browser. Choose **Use device code** if the browser cannot return to this computer.
3. After login exits, choose **New Copilot**. Use `/user` to switch accounts or `/logout` to sign out. Copilot CLI handles GitHub credentials.

The sidebar automatically refreshes from the selected Copilot profile’s session index. Select a session to resume. **F8** cycles through available tabs and keeps their terminals running. On Windows, starting another login can replace the active Copilot terminal, so finish any running task first.

## Claude Code

Install [Claude Code](https://code.claude.com/docs/en/setup) on the computer running NeuralDeck. Restart NeuralDeck and choose **Claude** or launch with `--claude`. If the tab is missing, set `NEURALDECK_CLAUDE_EXE` to the absolute path of `claude` or `claude.exe`.

Choose **Sign in with Claude** for browser sign-in, then **New Claude**. Claude Code manages its own credentials. You can also open Claude with an existing login. On Linux, use `--claude --project "/absolute/project/path"` to start in a specific folder.

The sidebar reads up to 1,000 recent local conversations from `~/.claude/projects` or the projects folder under `CLAUDE_CONFIG_DIR`. Select a row to resume in the recorded project folder when available. Linux keeps open conversations running while you switch. On Windows, opening another Claude conversation replaces the current one. Press **F1** for shortcuts.

## Local Freebuff

Install the Freebuff CLI separately. To start without a CloudCLI account, launch NeuralDeck with `--freebuff` or choose **Freebuff** on the sign-in screen.

- **Linux** looks for `freebuff` on PATH or in `~/.local/bin`. Choose **Freebuff** at sign-in. For a custom installation, set `NEURALDECK_FREEBUFF_EXE` to the absolute executable path and restart NeuralDeck.

- **Windows** looks for `freebuff.exe` on PATH and in the local bin, WinGet links and npm directories. Set `NEURALDECK_FREEBUFF_EXE` to select a specific executable.

The **Freebuff** tab opens beside **Hermes**. Use **F8** or the header tabs to switch terminals. Both stay running while you switch. A new terminal starts in your home directory. Right-click **Freebuff** to open a new session or choose **Sign in with Freebuff…** to run the interactive `freebuff login` flow. Freebuff manages its own credentials.

Select a local session to resume it. NeuralDeck reads up to 1,000 conversations from `~/.config/manicode/projects/*/chats` in read-only mode and resumes them with `freebuff --continue`. Each conversation starts in its saved project folder. Press **F1** for command shortcuts or use `/help` in Freebuff.

## Local Hermes

Install the [Hermes Agent CLI](https://hermesagent.com/docs/getting-started/installation) separately. To start without a CloudCLI account, launch NeuralDeck with `--hermes` or choose your local profile on the sign-in screen.

- **Linux** looks for `hermes` on PATH or in `~/.local/bin`. Choose **Hermes** at sign-in.
- **Windows** uses ConPTY and requires a native `hermes.exe`. Choose **Hermes** at sign-in. NeuralDeck checks the Hermes home directory's `bin` folder, common virtual environments and PATH. For a custom installation, set `NEURALDECK_HERMES_EXE` to the absolute path of the CLI executable and restart NeuralDeck. A WSL-only installation or a desktop GUI executable won't work here.

Use **F8** or the **Hermes** and **Codex** header tabs to switch terminals. Both stay running while you switch. Hermes runs on this computer with your existing agent configuration and model provider. A new terminal starts in your home directory.

On Linux, right-click **Hermes** to switch between saved profiles or choose **Profiles and sign-in…**. Each open profile keeps its own conversations running. On Windows, click the active **Hermes** tab again. Choose **Use profile** (Windows **Use Hermes**) to switch or **Sign in** (Windows **Sign in with Hermes**) to run the interactive `hermes model` provider setup. After setup exits, click **New Hermes**. Hermes manages its own credentials.

Select a local session to resume it. NeuralDeck reads up to 1,000 visible local conversations from `$HERMES_HOME/state.db` (normally under `~/.hermes` on Linux or `%LOCALAPPDATA%\hermes` on Windows) in read-only mode. It skips archived, empty and gateway sessions. Press **F1** for command shortcuts or use `/help` in Hermes.

## Saved CloudCLI logins

On Linux, right-click **Codex** and choose **CloudCLI logins…** or open **Settings → Codex connection**. On Windows, click the active **Codex** tab or open **Settings → Saved logins**. Select **New CloudCLI login** to add an account. For a saved account, leave the password blank and choose **Sign in**. If the token has expired, enter your password again. Each account has its own starting directory and read status. Linux keeps open CloudCLI account terminals running while you switch. Windows replaces the CloudCLI terminal and keeps Hermes open.

Use **Forget saved login** (Windows **Forget**) for an inactive account. Use **Settings → Sign out** to remove the active CloudCLI account. Saved CloudCLI logins authenticate to your server. Codex uses the credentials configured on that server.

## Everyday controls

Drag an empty part of the toolbar to move the window. Double-click it to maximize or restore. NeuralDeck remembers the window size and whether it was maximized when you closed it.

Use the themed scrollbar on the right to review terminal history. When Codex or Copilot controls scrolling, the arrows and drag handle send Page Up and Page Down. On Linux, the mouse wheel over a full-screen Codex conversation also sends page keys when there is no native scrollback. NeuralDeck follows Copilot’s on-screen scrollbar when visible. For Codex, the handle estimates how far you are from the latest message.

Selecting a session that NeuralDeck recognizes as active brings its terminal into focus. Selecting a different session replaces the terminal for that provider. Let running tasks finish before switching sessions. To switch providers and keep their terminals open, use **F8**.

The visible sessions list checks for changes every five seconds on the active tab. Checks pause while the sidebar is hidden or the window is minimized. Press **F5** for an immediate refresh. An alternate icon, dot or Windows asterisk marks sessions with activity since you last opened them. NeuralDeck treats the first list as read and keeps encrypted read times on this device until sign-out. CloudCLI supplies activity timestamps, so changes other than messages can also trigger a marker.

### Files

Press **F9** or click **Files** on the bottom bar to open or close the file manager below the terminal. On Linux, drag the divider to resize it. **Current** returns to the terminal’s working folder. When a shell does not report directory changes, NeuralDeck uses its starting folder.

- Double-click a folder to enter it or a text file to preview it (up to 256 KiB). Use **Up** to go back a level.
- Use **+ File**, **+ Folder**, **Rename**, or **Copy path**. **Delete** and the Delete key ask for confirmation first.
- CloudCLI Codex and Bash browse the CloudCLI server. File operations are limited to registered projects and the entries CloudCLI exposes. Remote deletion is permanent, including a folder’s contents.
- SSH terminals browse the connected server using Python 3 over the existing connection. The server must allow additional SSH channels. **Current** uses the terminal’s reported directory or the remote login folder. Rename uses GNU `mv`. Confirmed deletes are permanent and include folder contents.
- Local Codex, Hermes, Copilot and Gemini browse local files. Linux moves deleted items to Trash. Windows requests the Recycle Bin when available.

In an SSH folder, choose **Upload** or drag a local file onto the panel and confirm. To download, select a remote file, choose **Download** and pick a new destination. You can cancel from the progress bar. Transfers support one regular file at a time. Choose **Replace** to overwrite an existing file after the transfer completes, or **Cancel** to keep it. Folders and symbolic links are excluded.

With the file list focused, use **↑ / ↓** to select an item, **Enter / →** to open or preview it and **Backspace / ←** to go up. **F2** renames, **F5** refreshes, **Ctrl+C** copies the path and **Delete** asks for confirmation. **Esc** returns focus to the terminal.

### Sessions and shortcuts

**Live conversation switching on Linux.** Select a conversation in the sidebar to load it once. Codex, Hermes, Gemini and Copilot keep named conversations running separately for each connection or profile. Each open conversation uses memory and may keep a local or remote agent running. Switching back restores the terminal and unfinished input while the process is alive. CloudCLI requests reattachment for existing conversations. A disconnected session may need to load again.

On SSH, **Initial** returns to the terminal opened at login. The server’s channel limit may reduce the number of open conversations. Right-click a background conversation and choose **Close terminal** to release its resources or before archiving or deleting it. Disconnecting closes all terminals for that connection and can interrupt tasks and transfers.

Right-click a session for actions supported by that provider. CloudCLI offers pin, rename, fork, archive, delete and copy ID. Use **Hide** to collapse the sidebar and the arrow tab to bring it back. **Settings** lets you override the theme font.

Click **?** beside **NEURALDECK** for the full shortcut list.

| Key | Action |
| --- | --- |
| F1 | Browse commands and skills |
| F2 / F3 | Focus session search / terminal |
| F4 | Preview and choose a theme |
| F5 | Refresh sessions and redraw the active CloudCLI Codex terminal on Linux |
| F6 | Open account settings |
| F7 | Draft text locally, then press Enter to paste it for review |
| F8 | Cycle through open accounts and terminals on Linux, or available providers on Windows |
| F9 | Open or close Files |
| Ctrl + Shift + C | Copy selected terminal text |
| Ctrl + V, Ctrl + Shift + V or Shift + Insert | Paste text or an image |
| Ctrl + C | Copy selected text, or interrupt when nothing is selected |

Drag across terminal text and press **Ctrl+C**, **Ctrl+Shift+C**, **Ctrl+Insert**, or right-click **Copy**. In SSH terminals and Linux CloudCLI Codex sessions, dragging selects text locally and single clicks still go to the remote program. SSH retains the selection for copying across screen redraws. In CloudCLI Codex sessions, screen updates wait while you select and resume when you copy, type, scroll or click away. They resume automatically after 30 seconds or 4 MiB of queued output. Hold **Shift** while dragging in other terminals if an application captures the mouse.

### Paste a screenshot

Copy an image (on Linux you can also copy a single PNG or JPEG file in your file manager), then use a paste shortcut or right-click **Paste** in the terminal. In Codex, NeuralDeck uploads the PNG to your CloudCLI server **as soon as you paste**, even if you discard the draft. Wait for the upload to finish before pressing Enter. The PNG limit is 10 MiB.

Hermes, Freebuff and Copilot use their own local image paste commands. The full Linux archive and AppImage include `wl-clipboard` for Wayland and `xclip` for X11. For compact and system builds, install the tool for your desktop. Bash and sign-in screens use text paste.

## Privacy and updates

Open **Settings → Sign out** to disconnect this client and remove its saved login and project path. Theme, font, sidebar and update preferences are kept. An open Hermes terminal stays available after CloudCLI sign-out.

While NeuralDeck is running, it renews open CloudCLI logins every 12 hours or sooner when the token is nearing expiry. The sidebar can stay hidden. If the token expires while the app is closed or offline, sign in again.

CloudCLI sign-in saves a token and discards the CloudCLI password. SSH destinations and optional SSH passwords are encrypted in the configuration. Anyone who can read both the configuration and the local key can recover those credentials. Linux uses libsodium with a per-user key in `~/.local/share/neuraldeck/credentials.key`. Windows uses DPAPI for the current user. The project path and display preferences remain readable.

Keep your configuration and key private. Share the original release archive only.

### Check for updates

Open **Settings → Check for updates** to compare the installed version with the latest stable GitHub release. Enable **Check for updates on startup** to run this check in the background when the client opens. It defaults to off. Checks contact GitHub directly without sending your CloudCLI credentials, project path or session data.

When a newer version is available, the toolbar shows **Settings ↑**. Select **View release** to read the release notes or **Update** to install the matching package. Keep NeuralDeck open while it downloads and verifies the SHA-256 checksum from GitHub. Restart when you’re ready to use the new version.

Updates require a writable installation folder. Archive installs keep your config and existing themes, adding any missing theme files. AppImage installs replace the image and keep your settings separately. If a package is unavailable or extraction fails, use **View release** for a manual upgrade.

For a manual archive update, close NeuralDeck, extract the new version to a fresh folder, then copy your existing `config.json` into it on the same machine and user account.

## Build from source

For a release build, match the version in `src/updates.hpp` and the Windows manifest to the GitHub release tag.

Build on Linux with a C++20 compiler. The scripts place packages and unpacked applications in `dist/`.

### Linux

Install CMake, pkg-config, GTK 3, VTE 2.91, libsoup 3, glib-networking, libsodium, SQLite 3, Fontconfig, nlohmann-json, binutils, tar, gzip, xz and zstd. The packaging script uses the Arch Linux library layout. The compact build uses ImageMagick 7 to reduce the color palette of theme previews and the largest background images. It preserves their pixel dimensions. Building the full archive also requires wl-clipboard, xclip and licenses.

```sh
./build-linux.sh compact
./build-linux.sh portable
```

Use `./build-linux.sh system` for a smaller package that relies on system libraries, or omit the argument to build all three variants.

### Build the Linux AppImage

On x86-64 Linux, install Docker, curl and the standard GNU command-line tools. With Docker running, use `./build-appimage.sh`. It checks the SHA-256 digest of the pinned AppImage runtime, builds in Debian 13 and writes `dist/NeuralDeck-x86_64.AppImage`. The first build downloads a compiler and the GTK development libraries into a local container image. Docker is only needed to build the file.

### Windows cross-build

Install the x86_64 MinGW-w64 GCC, G++ and windres tools plus 7-Zip.

```sh
./build-windows.sh 7z x64
```

Use `zip` in place of `7z` for a ZIP archive. Omit `x64` to also build 32-bit Windows with the i686 toolchain.

Bundled font licenses are in [themes/fonts/licenses](themes/fonts/licenses). Vendored library notices are in [third_party](third_party).
