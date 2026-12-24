![First Phoenix · Discord themes & effects · by wess_on](screenshots/first-phoenix.jpg)

**English** · [Русский](README.ru.md)　 / 　[Latest release](https://github.com/wess-on/First-Phoenix/releases/latest)　 / 　[Discord · wess_on](https://discord.com/users/1378771734273982554)

# First Phoenix · Linux and Android

**[Download the Linux launcher](https://github.com/wess-on/First-Phoenix/releases/download/v1.2.0/First-Phoenix-linux-x86_64.tar.gz)** · **[Download the Android launcher](https://github.com/wess-on/First-Phoenix/releases/download/v1.2.1/First-Phoenix.apk)** · [Classic for Windows and Linux](https://github.com/wess-on/First-Phoenix/releases/tag/v1.0.0)

First Phoenix checks your setup before you run Discord Phoenix or install the Android mod. Open a device card to see what passed, what needs attention and what to do next. The launcher UI is in Russian.

![First Phoenix on Linux with an Android tablet connected](screenshots/launcher-linux.png)

## Install the launcher

### Linux x86-64 · Wayland

Install Python 3.11+, PyGObject, GTK 4 and libadwaita 1.4+. You need the official Discord Phoenix desktop client and the [native runtime dependencies](docs/PHOENIX-PUBLIC.md). Download the Linux archive above. Compare its SHA-256 with the [release notes](https://github.com/wess-on/First-Phoenix/releases/tag/v1.2.0), then run these commands from your download folder.

```bash
sha256sum First-Phoenix-linux-x86_64.tar.gz
tar -xzf First-Phoenix-linux-x86_64.tar.gz
cd First-Phoenix-linux-x86_64
bash install.sh
```

Open **First Phoenix** from your application menu. Quit Discord completely, including its tray app, then select **Запустить Discord** in the Linux card. Press **F8** or open **User Settings → by wess_on** to customize Discord. The archive includes the signed v1.1.0 native module. No separate module download or compiler is required.

- The installer writes to your XDG user data directory. No sudo or changes to startup settings. For portable use, skip `install.sh` and run `bash tools/phoenix-launcher.sh` in the extracted directory.
- The Linux checks cover CPU architecture, a live Wayland socket, executable format and linked libraries. Set `DISCORD_PHOENIX_BIN` to the full path of a custom `discord-phoenix` executable. Use **F5** to check again.
- For a machine-readable report, run `bash tools/phoenix-launcher.sh --check-json`. Remove paths and device serials before sharing. Read `ready` and `blockers` to determine whether an action is available.
- The launcher verifies prerequisites. Discord updates can still affect individual features.

### Android · phone or tablet

1. Install **First-Phoenix.apk** and open First Phoenix. The launcher runs on Android 9+ and checks Android API level, supported ABIs, storage and the installed Discord package. The **parity-v30 mod requires Android 13+ and arm64-v8a**.
2. Tap **Скачать и установить**, leave the URL blank and tap **Скачать**. If prompted, allow installs from First Phoenix, then repeat. Launcher 1.2.1 downloads parity-v30 (244 MiB) through a Cloudflare Worker, checks all six APKs against their embedded SHA-256 hashes and asks Android to confirm installation.
3. If already installed, tap **Запустить Discord** to launch or **Проверить загрузку** to test the download without reinstalling. A direct HTTPS ZIP link or six local APKs can also be used.

A different signing certificate or a newer installed version blocks the update. The launcher never uninstalls Discord. The Linux launcher also supports ADB with explicit device selection. See the [detailed setup guide in Russian](docs/LAUNCHER.md) for the local directory layout and build instructions.

### Classic · Windows and Linux

Classic remains a separate [v1.0.0 release](https://github.com/wess-on/First-Phoenix/releases/tag/v1.0.0). Use the Classic files for your platform and follow the instructions below.

> First Phoenix is an unofficial modification. Use it at your own risk. On Linux the mod runs in memory. Android installation uses a locally signed Discord package. It does not unlock paid features.


## Inside Discord settings

![Alternating screenshots of the Phoenix and Classic settings tabs](screenshots/settings.gif)

Full-size screenshots · [Phoenix](screenshots/phoenix-settings.png) · [Classic](screenshots/classic-settings.png)

### Phoenix Native

- Switch between Sakura, Matrix, Cyberpunk, Ocean, Winter, Sunset, Crimson and Clean without restarting Discord.
- Pick a JPEG or PNG wallpaper. Match the accent color to the image and set panel opacity from 5% to 100%.
- Add petals, snow, sparks or Matrix rain. Choose a built-in font or load a local TTF file. Restart Discord to apply font changes.
- Hide Nitro, Shop, Quests, Friends, Active Now, Message Requests or the gift button. Save up to three profiles or schedule day and night themes.
- **New in v1.1.0 — Plugins tab:** chat tools (**F9**, `wl-clipboard`), manual version history by message link, reading mode (**F10**), sandboxed **Lua 5.4** widgets and reply templates.
- **New in v1.1.0 — Signed release:** Ed25519 release signature verification and updated closed core.

### Classic Launcher

Classic adds avatar frames, per-server and per-DM themes, local plugins and telemetry filters. The launcher connects through an Electron debugging pipe without opening a listening port.

## Install Classic from [v1.0.0](https://github.com/wess-on/First-Phoenix/releases/tag/v1.0.0)

### Classic on Windows

Install Node.js 22 or later. Run `First-Phoenix-Classic.exe` to unpack the launcher into `%LOCALAPPDATA%\First-Phoenix-Classic\`. If you chose the ZIP, extract it and start `run-windows.bat` or the executable.

### Classic on Linux

With Node.js and npm installed, run these commands from the download directory.

```bash
mkdir -p first-phoenix-classic
tar -xzf discord-by-wess-classic-v1.0.0.tar.gz -C first-phoenix-classic
cd first-phoenix-classic
npm install
npm run discord
```

On either platform, press **Ctrl+Shift+L** to open Classic settings.

## Repository structure

This repository publishes the open-source parts of **First Phoenix** (UI, theme/font/wallpaper patchers, Lua plugins, chat tools, launchers, and Classic Electron mod) while keeping the proprietary core distributed as the prebuilt archive `phoenix/native/core/libwess_core.a` verified by `core/SHA256SUMS`.

- `android/launcher/` — Android application, reference hashes and APK build script.
- `tools/phoenix-launcher.py`, `tools/phoenix_checks.py`, `tools/launcher-ui/` — Linux UI and compatibility checks.
- `phoenix/native/` — open-source C++20 modules (`elf_scanner`, `theme_patcher`, `theme_presets`, `font_patcher`, `wallpaper`, `plugins`, `chat_tools`, `message_log`, `message_rpc.mjs`, `wayland_ui`, `loader`, `CMakeLists.txt`).
- `phoenix/native/core/` — closed static core (`libwess_core.a`), `SHA256SUMS` and Ed25519 `public.pem`.
- `phoenix/plugins/` — built-in Lua 5.4 widget and reply templates.
- `launcher/`, `src/`, `plugins/`, `themes/`, `config.json` — Classic (Electron) launcher, UI, schema, themes and local plugins.
- `tools/` — launch, theme-switching, desktop-shortcut scripts and RPC tests.
- `docs/` — technical guides ([PHOENIX-PUBLIC.md](docs/PHOENIX-PUBLIC.md), [PHOENIX-PLUGINS.md](docs/PHOENIX-PLUGINS.md), [PLUGINS.md](docs/PLUGINS.md)).

> Private core sources and signing keys are never published. For full-tree Ed25519 verification, download the signed release tarball from [v1.1.0](https://github.com/wess-on/First-Phoenix/releases/tag/v1.1.0).

## Compatibility reports

Tried another desktop or Discord build? [Message wess_on on Discord](https://discord.com/users/1378771734273982554) with your OS, desktop environment, client version and what happened. Remove private details from screenshots.

---

**by wess · creator wess_on** · [NOTICE.txt](NOTICE.txt)
