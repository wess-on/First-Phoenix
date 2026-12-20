![First Phoenix · Discord themes & effects · by wess_on](screenshots/first-phoenix.jpg)

**English** · [Русский](README.ru.md)　 / 　[Latest release](https://github.com/wess-on/First-Phoenix/releases/latest)　 / 　[Discord · wess_on](https://discord.com/users/1378771734273982554)

# First Phoenix — custom themes for Discord Phoenix and Classic

Open **User Settings → by wess_on** to change your Discord wallpaper, fonts, colors and animated effects. Try Sakura with falling petals or switch to a clean layout and hide the panels you rarely use. Changes are local and require no Nitro subscription.

> First Phoenix is an unofficial desktop mod. Client modifications may violate Discord’s terms. Use at your own risk. The mod leaves Discord files on disk intact and does not unlock paid features.

## Choose your download

You need the official Discord desktop app. Quit it completely, including the tray icon, before launching the mod.

| Discord client | System | Download |
|---|---|---|
| Phoenix · Rust / GPUI | Linux x86-64 · Wayland | [v1.1.0 Phoenix Native (.tar.gz)](https://github.com/wess-on/First-Phoenix/releases/download/v1.1.0/phoenix-linux-x86_64.tar.gz) · [`.sig`](https://github.com/wess-on/First-Phoenix/releases/download/v1.1.0/phoenix-linux-x86_64.tar.gz.sig) · [`.sha256`](https://github.com/wess-on/First-Phoenix/releases/download/v1.1.0/phoenix-linux-x86_64.tar.gz.sha256) · [`public.pem`](https://github.com/wess-on/First-Phoenix/releases/download/v1.1.0/phoenix-release-public.pem) |
| Classic · Electron | Linux | [v1.0.0 Classic (.tar.gz)](https://github.com/wess-on/First-Phoenix/releases/download/v1.0.0/discord-by-wess-classic-v1.0.0.tar.gz) |
| Classic · Electron | Windows · Node.js 22+ | [v1.0.0 Classic (.exe)](https://github.com/wess-on/First-Phoenix/releases/download/v1.0.0/First-Phoenix-Classic.exe) · [ZIP](https://github.com/wess-on/First-Phoenix/releases/download/v1.0.0/discord-by-wess-classic-v1.0.0-windows.zip) |

**Tested on** Arch Linux + Hyprland · AMD Radeon RX 6700 XT · Phoenix `2.0.101989` / Classic `1.0.176`. Other Linux environments and current Windows builds are unverified.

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

## Installation

### Phoenix on Linux (v1.1.0)

Required runtime dependencies: **OpenSSL (`libcrypto`, Ed25519)**, GNU `sha256sum`, **Node.js 22+**, `npm`, `wayland-client`, `cairo`, `libjpeg`, `libpng`, **Lua 5.4**, `glib-2.0`, `gio-2.0` and `pangocairo`. Optional: `wl-clipboard` (chat tools) and `zenity` (file picker).

Verify the release signature before extracting (expected `phoenix-release-public.pem` SHA-256: `ee72a47333e6395580f8441c62d00fe58aad4bef4b7e7631b0079c2fba1b7c0c`):

```bash
sha256sum phoenix-release-public.pem
openssl pkeyutl -verify -pubin -inkey phoenix-release-public.pem -rawin \
  -in phoenix-linux-x86_64.tar.gz -sigfile phoenix-linux-x86_64.tar.gz.sig
tar -xzf phoenix-linux-x86_64.tar.gz
cd phoenix-linux-x86_64
npm run phoenix:native
```

Open **User Settings → by wess_on** or press **F8** or **Ctrl+Shift+L**. The settings panel shown above is in Russian.

| Task | Command |
|---|---|
| Add a desktop shortcut | `npm run phoenix:native:desktop` |
| Apply Sakura | `npm run phoenix:native:set -- sakura` |
| Launch without plugins | `WESS_PLUGINS_OFF=1 npm run phoenix:native` |
| Start with the floating panel if the settings tab fails | `WESS_NATIVE_TAB=0 npm run phoenix:native` |
| Local rebuild from included open sources (skips signature for 1 run) | `WESS_REBUILD=1 npm run phoenix:native` |
| Specify your Discord executable | `DISCORD_PHOENIX_BIN=/path/to/discord-phoenix npm run phoenix:native` |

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
