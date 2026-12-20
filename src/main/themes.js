// Пользовательский CSS: берём файл из themes/ (имя в config.json),
// вставляем в страницу и перевставляем при каждом сохранении файла.
const fs = require('fs');
const path = require('path');
const { log } = require('./log');

const ROOT = path.join(__dirname, '../..');
const THEMES_DIR = path.join(ROOT, 'themes');
const CONFIG_PATH = path.join(ROOT, 'config.json');

function readActiveThemeName() {
  try {
    return JSON.parse(fs.readFileSync(CONFIG_PATH, 'utf8')).theme || null;
  } catch {
    return null;
  }
}

function initThemes(win) {
  const wc = win.webContents;
  let cssKey = null; // ключ, возвращаемый insertCSS, нужен для удаления старого CSS

  async function apply() {
    if (wc.isDestroyed()) return;
    // Сначала убираем прошлую версию, чтобы стили не наслаивались.
    if (cssKey) {
      await wc.removeInsertedCSS(cssKey).catch(() => {});
      cssKey = null;
    }
    const name = readActiveThemeName();
    if (!name) return;
    // path.basename защищает от выхода за пределы themes/ (например "../../x").
    const file = path.join(THEMES_DIR, path.basename(name));
    try {
      const css = fs.readFileSync(file, 'utf8');
      cssKey = await wc.insertCSS(css);
      log('themes', `применена тема ${path.basename(file)}`);
    } catch (err) {
      log('themes', `не удалось прочитать ${file}: ${err.message}`);
    }
  }

  // insertCSS живёт до перезагрузки страницы, поэтому применяем заново после загрузки.
  wc.on('did-finish-load', apply);

  // Горячая перезагрузка. Следим за папкой, а не за файлом: многие редакторы
  // сохраняют через замену файла, и watcher на сам файл тогда теряется.
  // fs.watch на Windows шлёт по несколько событий на одно сохранение — делаем debounce.
  let timer = null;
  const onChange = () => {
    clearTimeout(timer);
    timer = setTimeout(apply, 150);
  };
  fs.mkdirSync(THEMES_DIR, { recursive: true });
  const themesWatcher = fs.watch(THEMES_DIR, onChange);
  // Смену темы в config.json тоже подхватываем (следим за корнем, фильтруем по имени).
  const configWatcher = fs.watch(ROOT, (_evt, filename) => {
    if (filename === 'config.json') onChange();
  });

  win.on('closed', () => {
    clearTimeout(timer);
    themesWatcher.close();
    configWatcher.close();
  });
}

module.exports = { initThemes };
