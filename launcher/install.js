// Установка ярлыка «Discord (custom)»: запуск лаунчера БЕЗ окна консоли, при желании автозапуск.
//
//   npm run shortcut             ярлык на рабочем столе и в меню приложений
//   npm run shortcut -- --startup   + автозапуск вместе с системой (папка пользователя, права админа не нужны)
//   npm run shortcut:remove      удалить ярлыки
//
// На Windows: .lnk-файлы и launcher-data/run.vbs.
// На Linux: .desktop-файлы в ~/.local/share/applications, ~/Desktop и ~/.config/autostart.
const fs = require('fs');
const path = require('path');
const { execFileSync } = require('child_process');

const ROOT = path.join(__dirname, '..');
const DATA_DIR = process.env.LSS_DATA_DIR || path.join(ROOT, 'launcher-data');
const args = process.argv.slice(2);
const wantStartup = args.includes('--startup');
const remove = args.includes('--remove');
const startupOff = args.includes('--startup-off'); // убрать только автозапуск (его вызывает переключатель в панели)

// ==================== Windows ====================
if (process.platform === 'win32') {
  const NAME = 'Discord (custom).lnk';
  function powershell(script, env) {
    return execFileSync('powershell', ['-NoProfile', '-Command', script], { env: { ...process.env, ...env } }).toString().trim();
  }

  function folders() {
    if (process.env.LSS_SHORTCUT_DIR) {
      const base = process.env.LSS_SHORTCUT_DIR;
      return { desktop: path.join(base, 'Desktop'), startup: path.join(base, 'Startup') };
    }
    const get = (kind) => powershell(`[Environment]::GetFolderPath('${kind}')`);
    return { desktop: get('Desktop'), startup: get('Startup') };
  }

  function iconPath() {
    try {
      const id = JSON.parse(fs.readFileSync(path.join(DATA_DIR, 'settings.json'), 'utf8')).shortcutIcon;
      if (typeof id === 'string' && /^[a-z]{2,12}$/.test(id) && id !== 'default') return require('./icons').locationSync(DATA_DIR, id);
    } catch { /* стиль по умолчанию */ }
    const base = path.join(process.env.LOCALAPPDATA || '', 'Discord');
    const ico = path.join(base, 'app.ico');
    return fs.existsSync(ico) ? ico + ',0' : path.join(base, 'Update.exe') + ',0';
  }

  const { desktop, startup } = folders();
  const desktopLnk = path.join(desktop, NAME);
  const startupLnk = path.join(startup, NAME);

  if (remove) {
    for (const f of [desktopLnk, startupLnk]) {
      if (fs.existsSync(f)) { fs.rmSync(f); console.log('удалён: ' + f); }
    }
    console.log('Готово. (Файл launcher-data/run.vbs можно удалить вручную, он безвреден.)');
    process.exit(0);
  }

  if (startupOff) {
    if (fs.existsSync(startupLnk)) { fs.rmSync(startupLnk); console.log('удалён: ' + startupLnk); }
    process.exit(0);
  }

  // 1) run.vbs: запускает «node launcher/index.js --hidden» с окном, скрытым (стиль 0).
  fs.mkdirSync(DATA_DIR, { recursive: true });
  const vbsPath = path.join(DATA_DIR, 'run.vbs');
  const q = (s) => `""${s}""`; // кавычка внутри строки VBS удваивается
  const vbs = [
    "' Запуск лаунчера Discord без окна консоли (создано launcher/install.js)",
    'Set sh = CreateObject("WScript.Shell")',
    `sh.CurrentDirectory = "${ROOT}"`,
    'extra = ""',
    'For Each a In WScript.Arguments: extra = extra & " " & a: Next',
    `sh.Run "${q(process.execPath)} ${q(path.join(ROOT, 'launcher', 'index.js'))} --hidden" & extra, 0, False`,
    '',
  ].join('\r\n');
  fs.writeFileSync(vbsPath, '﻿' + vbs, 'utf16le');

  // 2) ярлыки: wscript.exe run.vbs
  const makeLnk = (file, extraArg = '') => {
    fs.mkdirSync(path.dirname(file), { recursive: true });
    powershell(
      '$s = (New-Object -ComObject WScript.Shell).CreateShortcut($env:LNK_PATH);'
      + '$s.TargetPath = "$env:WINDIR\\System32\\wscript.exe";'
      + '$s.Arguments = \'"\' + $env:LNK_VBS + \'" \' + $env:LNK_ARGS;'
      + '$s.WorkingDirectory = $env:LNK_ROOT;'
      + '$s.IconLocation = $env:LNK_ICON;'
      + '$s.Description = "Discord с кастомной темой и без телеметрии";'
      + '$s.Save()',
      { LNK_PATH: file, LNK_VBS: vbsPath, LNK_ROOT: ROOT, LNK_ICON: iconPath(), LNK_ARGS: extraArg },
    );
    console.log('создан ярлык: ' + file);
  };

  makeLnk(desktopLnk);
  if (wantStartup) makeLnk(startupLnk, '--minimized');

  // 3) Предупреждение о собственном автозапуске Discord
  if (wantStartup && !process.env.LSS_SHORTCUT_DIR) {
    try {
      const out = execFileSync('reg', ['query', 'HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Run', '/v', 'Discord'], { stdio: ['ignore', 'pipe', 'ignore'] }).toString();
      if (out.includes('Discord')) {
        console.log('\nВНИМАНИЕ: у Discord включён собственный автозапуск. Выключите его (Настройки Discord → '
          + 'Настройки Windows → «Открывать Discord»), иначе обычный Discord будет стартовать раньше лаунчера.');
      }
    } catch { /* skip */ }
  }

  console.log('\nГотово. Запускайте Discord ярлыком «' + NAME.replace('.lnk', '') + '». Лог: ' + path.join(DATA_DIR, 'launcher.log'));
  process.exit(0);
}

// ==================== Linux ====================
if (process.platform === 'linux') {
  const DESKTOP_NAME = 'discord-custom.desktop';

  function linuxFolders() {
    if (process.env.LSS_SHORTCUT_DIR) {
      const base = process.env.LSS_SHORTCUT_DIR;
      return {
        desktop: path.join(base, 'Desktop'),
        apps: path.join(base, 'applications'),
        startup: path.join(base, 'autostart'),
      };
    }
    const home = process.env.HOME || '';
    return {
      desktop: path.join(home, 'Desktop'),
      apps: path.join(home, '.local', 'share', 'applications'),
      startup: path.join(home, '.config', 'autostart'),
    };
  }

  function linuxIconPath() {
    try {
      const id = JSON.parse(fs.readFileSync(path.join(DATA_DIR, 'settings.json'), 'utf8')).shortcutIcon;
      if (typeof id === 'string' && /^[a-z]{2,12}$/.test(id) && id !== 'default') {
        return require('./icons').locationSync(DATA_DIR, id);
      }
    } catch { /* skip */ }
    return require('./icons').locationSync(DATA_DIR, 'default');
  }

  const { desktop, apps, startup } = linuxFolders();
  const desktopFile = path.join(desktop, DESKTOP_NAME);
  const appFile = path.join(apps, DESKTOP_NAME);
  const startupFile = path.join(startup, DESKTOP_NAME);

  if (remove) {
    for (const f of [desktopFile, appFile, startupFile]) {
      if (fs.existsSync(f)) { fs.rmSync(f); console.log('удалён: ' + f); }
    }
    console.log('Готово. Ярлыки и автозапуск удалены.');
    process.exit(0);
  }

  if (startupOff) {
    if (fs.existsSync(startupFile)) { fs.rmSync(startupFile); console.log('удалён: ' + startupFile); }
    process.exit(0);
  }

  const icon = linuxIconPath();
  const launcherPath = path.join(ROOT, 'launcher', 'index.js');
  const nodeBin = process.execPath;

  const createDesktopEntry = (file, extraArgs = '', isAutostart = false) => {
    fs.mkdirSync(path.dirname(file), { recursive: true });
    const content = [
      '[Desktop Entry]',
      'Type=Application',
      'Name=Discord (custom)',
      'Comment=Discord с кастомной темой и без телеметрии',
      `Exec="${nodeBin}" "${launcherPath}" ${extraArgs}`.trim(),
      `Icon=${icon}`,
      'Terminal=false',
      'Categories=Network;InstantMessaging;',
      'StartupWMClass=discord',
      ...(isAutostart ? ['X-GNOME-Autostart-enabled=true'] : ['MimeType=x-scheme-handler/discord;']),
      '',
    ].join('\n');
    fs.writeFileSync(file, content, { encoding: 'utf8', mode: 0o755 });
    console.log('создан ярлык: ' + file);
  };

  createDesktopEntry(appFile, '--hidden');
  createDesktopEntry(desktopFile, '--hidden');
  if (wantStartup) {
    createDesktopEntry(startupFile, '--minimized', true);
  }

  console.log('\nГотово. Ярлыки созданы на рабочем столе и в меню приложений. Лог: ' + path.join(DATA_DIR, 'launcher.log'));
  process.exit(0);
}

console.error('Платформа ' + process.platform + ' не поддерживается.');
process.exit(1);
