// Логгер main-процесса.
// Почему не просто console.log: на Windows запись в консоль синхронная. Если консоль
// «зависла» (например, в терминале выделен текст), главный процесс Electron
// блокируется, и окно перестаёт отвечать. Поэтому пишем в файл асинхронно,
// а в консоль выводим только при запуске с флагом --verbose (npm run dev).
const fs = require('fs');
const path = require('path');
const { app } = require('electron');

const VERBOSE = process.argv.includes('--verbose');
let stream = null;

function getStream() {
  if (!stream) {
    const dir = app.getPath('userData');
    fs.mkdirSync(dir, { recursive: true });
    stream = fs.createWriteStream(path.join(dir, 'lss-ds.log'), { flags: 'a' });
    stream.on('error', () => {}); // ошибки логирования не должны ронять приложение
  }
  return stream;
}

function log(tag, message) {
  const line = `${new Date().toISOString()} [${tag}] ${message}`;
  getStream().write(line + '\n'); // асинхронно, не блокирует main
  if (VERBOSE) console.log(line);
}

module.exports = { log, VERBOSE };
