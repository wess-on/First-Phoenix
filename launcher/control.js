// Локальная команда виджета: запросить завершение Discord у собственного лаунчера.
const fs = require('fs');
const path = require('path');
const root = path.join(__dirname, '..');
const dataDir = process.env.LSS_DATA_DIR || path.join(root, 'launcher-data');
if (process.platform !== 'linux' || process.argv[2] !== 'quit') {
  console.error('Использование на Linux: node launcher/control.js quit');
  process.exitCode = 1;
} else {
  try {
    const phoenix=require('../phoenix/display/control');
    if (!process.env.DISCORD_PATH && phoenix.session()) {
      phoenix.main(['quit']);
      return;
    }
    const pid = Number(fs.readFileSync(path.join(dataDir, 'launcher.pid'), 'utf8').trim());
    if (!Number.isSafeInteger(pid) || pid < 2 || pid === process.pid) throw new Error('некорректный PID лаунчера');
    const args = fs.readFileSync(`/proc/${pid}/cmdline`).toString().split('\0');
    if (!args[1] || fs.realpathSync(path.resolve(args[1])) !== fs.realpathSync(path.join(__dirname, 'index.js'))) {
      throw new Error('PID не принадлежит лаунчеру проекта');
    }
    process.kill(pid, 'SIGUSR2');
  } catch (err) {
    console.error('Не удалось отправить команду выхода: ' + err.message);
    process.exitCode = 1;
  }
}
