![First Phoenix · Discord themes & effects · by wess_on](screenshots/first-phoenix.jpg)

**English** · [Русский](README.ru.md)　 / 　[Latest release](https://github.com/wess-on/First-Phoenix/releases/latest)　 / 　[Discord · wess_on](https://discord.com/users/1378771734273982554)

# First Phoenix — custom themes for Discord Phoenix and Classic

Open **User Settings → by wess_on** to change your Discord wallpaper, fonts, colors and animated effects. Try Sakura with falling petals or switch to a clean layout and hide the panels you rarely use. Changes are local and require no Nitro subscription.

> First Phoenix is an unofficial desktop mod. Client modifications may violate Discord’s terms. Use at your own risk. The mod leaves Discord files on disk intact and does not unlock paid features.

## Choose your download

You need the official Discord desktop app. Quit it completely, including the tray icon, before launching the mod.

| Discord client | System | Download · v1.0.0 |
|---|---|---|
| Phoenix · Rust / GPUI | Linux x86-64 · Wayland | [Phoenix Native (.tar.gz)](https://github.com/wess-on/First-Phoenix/releases/download/v1.0.0/discord-by-wess-phoenix-linux-x86_64.tar.gz) |
| Classic · Electron | Linux | [Classic (.tar.gz)](https://github.com/wess-on/First-Phoenix/releases/download/v1.0.0/discord-by-wess-classic-v1.0.0.tar.gz) |
| Classic · Electron | Windows · Node.js 22+ | [Classic (.exe)](https://github.com/wess-on/First-Phoenix/releases/download/v1.0.0/First-Phoenix-Classic.exe) · [ZIP](https://github.com/wess-on/First-Phoenix/releases/download/v1.0.0/discord-by-wess-classic-v1.0.0-windows.zip) |

**Tested on** Arch Linux + Hyprland · AMD Radeon RX 6700 XT · Phoenix `2.0.101989` / Classic `1.0.176`. Other Linux environments and current Windows builds are unverified.

## Inside Discord settings

![Alternating screenshots of the Phoenix and Classic settings tabs](screenshots/settings.gif)

Full-size screenshots · [Phoenix](screenshots/phoenix-settings.png) · [Classic](screenshots/classic-settings.png)

### Phoenix Native

- Switch between Sakura, Matrix, Cyberpunk, Ocean, Winter, Sunset, Crimson and Clean without restarting Discord.
- Pick a JPEG or PNG wallpaper. Match the accent color to the image and set panel opacity from 5% to 100%.
- Add petals, snow, sparks or Matrix rain. Choose a built-in font or load a local TTF file. Restart Discord to apply font changes.
- Hide Nitro, Shop, Quests, Friends, Active Now, Message Requests or the gift button. Save up to three profiles or schedule day and night themes.

### Classic Launcher

Classic adds avatar frames, per-server and per-DM themes, local plugins and telemetry filters. The launcher connects through an Electron debugging pipe without opening a listening port.

## Installation

### Phoenix on Linux

Install the Wayland client library, Cairo, libjpeg-turbo and libpng. Zenity is optional for file selection. From the directory containing the downloaded archive, run the following commands.

```bash
mkdir -p ~/first-phoenix
tar -xzf discord-by-wess-phoenix-linux-x86_64.tar.gz -C ~/first-phoenix
cd ~/first-phoenix
./run-phoenix.sh
```

Open **User Settings → by wess_on** or press **F8** or **Ctrl+Shift+L**. The settings panel shown above is in Russian.

| Task | Command |
|---|---|
| Add a desktop shortcut | `./install-desktop.sh` |
| Apply Sakura | `./set-theme.sh sakura` |
| Start with the floating panel if the settings tab fails | `WESS_NATIVE_TAB=0 ./run-phoenix.sh` |
| Specify your Discord executable | `DISCORD_PHOENIX_BIN=/path/to/discord-phoenix ./run-phoenix.sh` |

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

## Compatibility reports

Tried another desktop or Discord build? [Message wess_on on Discord](https://discord.com/users/1378771734273982554) with your OS, desktop environment, client version and what happened. Remove private details from screenshots.

---

**by wess · creator wess_on** · [NOTICE.txt](NOTICE.txt)
