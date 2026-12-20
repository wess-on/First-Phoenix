// Значки ярлыков «Discord (custom)»: родной значок Discord + украшение выбранного стиля (тыква, привидение…).
// На Windows картинки рисует launcher/icons.ps1 (GDI+) и кладёт в launcher-data/icons/<стиль>.ico.
// На Linux используются PNG-значки из launcher-data/icons/<стиль>.png (или родной системный значок).
// Меняется только значок самих ярлыков (рабочий стол, меню и автозагрузка), файлы Discord не затрагиваются.
const fs = require('fs');
const path = require('path');
const { execFile, execFileSync } = require('child_process');

const PS1 = path.join(__dirname, 'icons.ps1');

// Стили для панели: [id, название]. Те же id разрешены в схеме настроек (shortcutIcon).
const ICON_STYLES = [
  ['default', 'Обычный Discord'], ['pumpkin', 'Хэллоуин: тыква'], ['ghost', 'Хэллоуин: привидение'], ['bat', 'Хэллоуин: летучие мыши'],
  ['witch', 'Хэллоуин: шляпа ведьмы'], ['web', 'Хэллоуин: паутина с пауком'], ['skull', 'Хэллоуин: череп'],
  ['moon', 'Ночь: луна и звёзды'], ['santa', 'Зима: шапка Деда Мороза'], ['sakura', 'Весна: сакура'], ['neon', 'Неоновое кольцо'],
];

const nativeBase = () => path.join(process.env.LOCALAPPDATA || '', 'Discord', 'app.ico');
const icoPath = (dataDir, id) => path.join(dataDir, 'icons', id + '.ico');
const pngPath = (dataDir, id) => path.join(dataDir, 'icons', id + '.png');
const psArgs = (id, out) => ['-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', PS1, '-Id', id, '-Base', nativeBase(), '-Out', out];

// Нужно ли (пере)рисовать: файла нет или скрипт рисования новее файла.
function stale(file) {
  try { return fs.statSync(PS1).mtimeMs > fs.statSync(file).mtimeMs; } catch { return true; }
}

const linuxBase = () => {
  const candidates = [
    '/usr/share/icons/hicolor/256x256/apps/discord.png',
    '/usr/share/pixmaps/discord.png',
  ];
  for (const c of candidates) {
    if (fs.existsSync(c)) return c;
  }
  return 'discord';
};

// Возвращает путь к значку для ярлыка.
function locationSync(dataDir, id) {
  if (process.platform === 'win32') {
    if (id === 'default') return fs.existsSync(path.join(path.dirname(nativeBase()), 'app.ico')) ? nativeBase() + ',0' : path.join(path.dirname(nativeBase()), 'Update.exe') + ',0';
    const out = icoPath(dataDir, id);
    if (stale(out)) execFileSync('powershell', psArgs(id, out), { windowsHide: true });
    return out + ',0';
  } else {
    if (id === 'default') return linuxBase();
    const png = pngPath(dataDir, id);
    if (fs.existsSync(png)) return png;
    const ico = icoPath(dataDir, id);
    if (fs.existsSync(ico)) {
      try {
        execFileSync('magick', [ico + '[0]', png]);
        return png;
      } catch { /* skip */ }
    }
    return linuxBase();
  }
}

function location(dataDir, id) {
  if (process.platform === 'win32') {
    return new Promise((resolve, reject) => {
      if (id === 'default') { resolve(locationSync(dataDir, id)); return; }
      const out = icoPath(dataDir, id);
      if (!stale(out)) { resolve(out + ',0'); return; }
      execFile('powershell', psArgs(id, out), { windowsHide: true }, (err) => (err ? reject(err) : resolve(out + ',0')));
    });
  } else {
    return Promise.resolve(locationSync(dataDir, id));
  }
}

// Меняет значок у уже существующих ярлыков.
function applyToShortcuts(files, iconLocation) {
  const existing = files.filter((f) => fs.existsSync(f));
  if (!existing.length) return Promise.resolve(0);
  if (process.platform === 'win32') {
    return new Promise((resolve, reject) => {
      execFile('powershell', ['-NoProfile', '-Command',
        "$sh = New-Object -ComObject WScript.Shell; foreach ($f in $env:LNK_LIST.Split('|')) { $s = $sh.CreateShortcut($f); $s.IconLocation = $env:LNK_ICON; $s.Save() }"],
      { windowsHide: true, env: { ...process.env, LNK_LIST: existing.join('|'), LNK_ICON: iconLocation } }, (err) => {
        if (err) { reject(err); return; }
        execFile('ie4uinit.exe', ['-show'], { windowsHide: true }, () => resolve(existing.length)); // обновление значков на рабочем столе
      });
    });
  } else {
    // Linux: обновляем строку Icon= в файлах .desktop
    let updated = 0;
    for (const f of existing) {
      try {
        let content = fs.readFileSync(f, 'utf8');
        if (/^Icon=.*$/m.test(content)) {
          content = content.replace(/^Icon=.*$/m, 'Icon=' + iconLocation);
        } else {
          content += '\nIcon=' + iconLocation;
        }
        fs.writeFileSync(f, content, 'utf8');
        updated++;
      } catch { /* skip */ }
    }
    return Promise.resolve(updated);
  }
}

module.exports = { ICON_STYLES, locationSync, location, applyToShortcuts };
