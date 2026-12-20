// Создание главного окна, которое открывает официальный веб-клиент Discord.
const path = require('path');
const { app, BrowserWindow, shell } = require('electron');

const DISCORD_URL = 'https://discord.com/app';

// Хосты, на которые окну разрешено переходить внутри себя.
// Всё остальное открывается во внешнем браузере (защита от подмены страницы).
const ALLOWED_HOSTS = ['discord.com', 'discordapp.com'];

function isAllowedUrl(url) {
  try {
    const { protocol, hostname } = new URL(url);
    if (protocol !== 'https:') return false;
    return ALLOWED_HOSTS.some((h) => hostname === h || hostname.endsWith('.' + h));
  } catch {
    return false;
  }
}

function createMainWindow(ses) {
  // User-Agent: убираем "Electron/x.y" и имя приложения, чтобы клиент выглядел
  // как обычный Chrome. Версия Chromium остаётся настоящей.
  const ua = app.userAgentFallback
    .replace(/\sElectron\/\S+/, '')
    .replace(new RegExp('\\s' + app.getName() + '/\\S+'), '');
  ses.setUserAgent(ua);

  const win = new BrowserWindow({
    width: 1280,
    height: 800,
    minWidth: 940,
    minHeight: 500,
    backgroundColor: '#313338',
    autoHideMenuBar: true,
    webPreferences: {
      preload: path.join(__dirname, '../preload/index.js'),
      // Безопасность: страница — чужой код, поэтому полная изоляция.
      contextIsolation: true,
      nodeIntegration: false,
      sandbox: true,
      // Проверка орфографии не нужна и стоит памяти.
      spellcheck: false,
    },
  });

  // Выдаём только нужные права (звук/видео, уведомления, полный экран).
  ses.setPermissionRequestHandler((_wc, permission, callback) => {
    callback(['media', 'notifications', 'fullscreen', 'clipboard-sanitized-write'].includes(permission));
  });

  // Навигация внутри окна — только на разрешённые хосты.
  win.webContents.on('will-navigate', (event, url) => {
    if (!isAllowedUrl(url)) {
      event.preventDefault();
      if (url.startsWith('https://')) shell.openExternal(url);
    }
  });

  // Новые окна (target=_blank и т.п.) никогда не создаём сами:
  // https-ссылки уходят в системный браузер, остальное блокируется.
  win.webContents.setWindowOpenHandler(({ url }) => {
    if (url.startsWith('https://')) shell.openExternal(url);
    return { action: 'deny' };
  });

  // Меню скрыто, поэтому горячие клавиши добавляем вручную.
  win.webContents.on('before-input-event', (event, input) => {
    if (input.type !== 'keyDown') return;
    const devtools = input.key === 'F12' || (input.control && input.shift && input.key.toLowerCase() === 'i');
    if (devtools) {
      win.webContents.toggleDevTools();
      event.preventDefault();
    } else if (input.control && !input.shift && input.key.toLowerCase() === 'r') {
      win.webContents.reload();
      event.preventDefault();
    }
  });

  win.loadURL(DISCORD_URL);
  return win;
}

module.exports = { createMainWindow, isAllowedUrl };
