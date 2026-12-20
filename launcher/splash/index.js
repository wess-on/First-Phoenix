// Отдельное окно заставки. Оно не имеет доступа к странице или данным Discord.
const { app, BrowserWindow } = require('electron');
const path = require('path');
let config = {};
try { config = JSON.parse(Buffer.from(process.argv[2] || '', 'base64').toString('utf8')); } catch { /* значения по умолчанию */ }
let window = null;
let closing = false;
const started = Date.now();
function finish() {
  if (closing) return;
  closing = true;
  const delay = Math.max(0, 900 - (Date.now() - started));
  setTimeout(() => {
    if (!window || window.isDestroyed()) { app.quit(); return; }
    window.webContents.executeJavaScript("document.body.classList.add('closing')").catch(() => {});
    setTimeout(() => { if (window && !window.isDestroyed()) window.close(); else app.quit(); }, 420);
  }, delay);
}
process.stdin.setEncoding('utf8');
process.stdin.on('data', (data) => { if (data.includes('done')) finish(); });
process.stdin.on('end', finish);
process.stdin.on('error', finish);
app.whenReady().then(() => {
  if (closing) return;
  window = new BrowserWindow({ width: 560, height: 310, resizable: false, frame: false, show: false,
    type: process.platform === 'linux' ? 'splash' : undefined,
    alwaysOnTop: true, skipTaskbar: true, backgroundColor: '#111018',
    webPreferences: { nodeIntegration: false, contextIsolation: true, sandbox: true } });
  window.once('ready-to-show', () => {
    if (!closing) {
      window.show();
      // Лаунчер ждёт этого сигнала до запуска Discord, чтобы его окна не опередили заставку.
      process.stdout.write('READY\n');
    }
  });
  window.on('closed', () => { window = null; app.quit(); });
  window.loadFile(path.join(__dirname, 'splash.html'), { query: {
    title: String(config.title || 'Запускаем кастомный Discord').slice(0, 80),
    color: /^#[0-9a-f]{6}$/i.test(config.color) ? config.color : '#ed91ca',
    style: ['glow', 'minimal', 'sakura'].includes(config.style) ? config.style : 'glow',
  } }).catch(finish);
});
app.on('window-all-closed', () => app.quit());
// Если родитель неожиданно завис, заставка не останется навсегда.
setTimeout(finish, 60000).unref();
