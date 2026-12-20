// Хранилище пользовательских настроек интерфейса (панель ⚙ в окне Discord).
// Файл: <userData>/settings.json. Значения проходят проверку здесь, в main-процессе:
// страница и preload — недоверенная сторона, им нельзя верить на слово.
const fs = require('fs');
const path = require('path');
const { app, ipcMain, dialog, nativeImage, BrowserWindow } = require('electron');
const { isAllowedUrl } = require('./window');

const { DEFAULTS, sanitize } = require('../shared/schema');

let current = { ...DEFAULTS };
let saveTimer = null;

function filePath() {
  return path.join(app.getPath('userData'), 'settings.json');
}

function load() {
  try {
    current = { ...DEFAULTS, ...sanitize(JSON.parse(fs.readFileSync(filePath(), 'utf8'))) };
  } catch {
    current = { ...DEFAULTS };
  }
}

// Запись с задержкой: ползунок шлёт десятки событий в секунду, а писать на диск нужно один раз.
function scheduleSave() {
  clearTimeout(saveTimer);
  saveTimer = setTimeout(() => fs.writeFile(filePath(), JSON.stringify(current, null, 2), () => {}), 300);
}

function initSettings() {
  load();

  // Принимаем сообщения только от страниц Discord (на случай чужого фрейма).
  const trusted = (event) => event.senderFrame && isAllowedUrl(event.senderFrame.url);

  ipcMain.handle('lss:settings:get', (event) => (trusted(event) ? current : null));

  ipcMain.on('lss:settings:set', (event, patch) => {
    if (!trusted(event)) return;
    current = { ...current, ...sanitize(patch) };
    scheduleSave();
  });

  ipcMain.handle('lss:settings:reset', (event) => {
    if (!trusted(event)) return null;
    current = { ...DEFAULTS };
    fs.rm(wallpaperPath(), { force: true }, () => {});
    scheduleSave();
    return current;
  });

  // ----- Своя картинка на фон -----
  // Диалог выбора файла открывает main-процесс (страница путей к файлам не видит).
  // Картинку уменьшаем до 1920 px по ширине и сохраняем как JPEG: так она занимает
  // меньше памяти (в декодированном виде ~8 МБ) и безопасно кладётся в CSS как data:-URL
  // (CSP Discord разрешает data: в изображениях, а свои протоколы — нет).
  ipcMain.handle('lss:wallpaper:choose', async (event) => {
    if (!trusted(event)) return null;
    const win = BrowserWindow.fromWebContents(event.sender);
    const { canceled, filePaths } = await dialog.showOpenDialog(win, {
      title: 'Выберите картинку для фона',
      properties: ['openFile'],
      filters: [{ name: 'Изображения', extensions: ['png', 'jpg', 'jpeg', 'bmp'] }],
    });
    if (canceled || !filePaths[0]) return null;
    try {
      const stat = await fs.promises.stat(filePaths[0]);
      if (stat.size > 40 * 1024 * 1024) return null; // слишком большой файл
      let img = nativeImage.createFromPath(filePaths[0]);
      if (img.isEmpty()) return null;
      if (img.getSize().width > 1920) img = img.resize({ width: 1920, quality: 'good' });
      const jpeg = img.toJPEG(88);
      await fs.promises.writeFile(wallpaperPath(), jpeg);
      current = { ...current, wallpaper: true };
      scheduleSave();
      return 'data:image/jpeg;base64,' + jpeg.toString('base64');
    } catch {
      return null;
    }
  });

  ipcMain.handle('lss:wallpaper:get', async (event) => {
    if (!trusted(event) || !current.wallpaper) return null;
    try {
      return 'data:image/jpeg;base64,' + (await fs.promises.readFile(wallpaperPath())).toString('base64');
    } catch {
      return null;
    }
  });

  ipcMain.handle('lss:wallpaper:clear', (event) => {
    if (!trusted(event)) return false;
    current = { ...current, wallpaper: false };
    fs.rm(wallpaperPath(), { force: true }, () => {});
    scheduleSave();
    return true;
  });

  // ----- Диагностика интерфейса -----
  // Отчёт о том, какие элементы и цвета стоят под основными областями окна.
  // Тексты сообщений и любые данные страницы в него не попадают — только имена классов и цвета.
  ipcMain.handle('lss:diag:save', async (event, report) => {
    if (!trusted(event) || typeof report !== 'string' || report.length > 300000) return null;
    const file = path.join(app.getPath('userData'), 'ui-report.txt');
    await fs.promises.writeFile(file, report, 'utf8');
    return file;
  });
}

function wallpaperPath() {
  return path.join(app.getPath('userData'), 'wallpaper.jpg');
}

module.exports = { initSettings };
