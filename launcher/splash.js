// Управление отдельной заставкой: не влияет на запуск Discord при ошибке.
const path = require('path');
const { spawn } = require('child_process');

function startSplash(settings, log = () => {}, onUnavailable = () => {}) {
  let executable;
  try { executable = require('electron').trim(); } catch { log('заставка недоступна: Electron не установлен'); return null; }
  const config = {
    title: settings.splashTitle,
    color: settings.splashColor,
    style: settings.splashStyle,
  };
  const env = { ...process.env };
  delete env.ELECTRON_RUN_AS_NODE;
  let child;
  try {
    // XWayland позволяет Hyprland распознать тип окна splash и не раскладывать его плиткой.
    const displayArgs = process.platform === 'linux' && env.WAYLAND_DISPLAY && env.DISPLAY ? ['--ozone-platform=x11'] : [];
    child = spawn(executable, [...displayArgs, path.join(__dirname, 'splash', 'index.js'), Buffer.from(JSON.stringify(config)).toString('base64')],
      { env, stdio: ['pipe', 'pipe', 'ignore'], windowsHide: false });
  } catch (err) { log('заставка недоступна: ' + err.message); return null; }
  let closed = false;
  let settleReady;
  let readySettled = false;
  const ready = new Promise((resolve) => { settleReady = (ok) => {
    if (readySettled) return;
    readySettled = true;
    clearTimeout(readyTimer);
    resolve(ok);
  }; });
  const readyTimer = setTimeout(() => {
    log('заставка не открылась за 5 секунд, продолжаем без неё');
    settleReady(false);
    onUnavailable();
    if (!closed) { closed = true; child.kill(); }
  }, 5000);
  child.stdout.setEncoding('utf8');
  let output = '';
  child.stdout.on('data', (data) => { output += data; if (output.includes('READY\n')) settleReady(true); });
  child.stdout.on('error', () => {});
  child.on('error', (err) => { log('ошибка заставки: ' + err.message); settleReady(false); onUnavailable(); });
  child.on('exit', () => { settleReady(false); if (!closed) onUnavailable(); });
  child.stdin.on('error', () => {});
  return {
    ready,
    finish() {
      if (closed) return;
      closed = true;
      if (child.stdin && !child.stdin.destroyed) child.stdin.end('done\n');
    },
  };
}
module.exports = { startSplash };
