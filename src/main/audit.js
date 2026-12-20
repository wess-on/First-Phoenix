// Режим аудита (npm run audit): собирает сводку ВСЕХ сетевых запросов приложения,
// чтобы найти телеметрию, которую мы ещё не блокируем. Только пассивное наблюдение:
// запросы не меняются, тела и заголовки (токены!) не читаются и не сохраняются.
//
// Используем onCompleted/onErrorOccurred — это другие события, чем onBeforeRequest,
// поэтому с блокировщиком телеметрии не конфликтуют.
const fs = require('fs');
const path = require('path');
const { app } = require('electron');

const counts = new Map(); // "МЕТОД хост/путь -> статус" => количество

// Длинные числовые ID (серверы, каналы, сообщения) заменяем на :id, чтобы схлопнуть адреса.
function normalize(rawUrl) {
  try {
    const u = new URL(rawUrl);
    const p = u.pathname.replace(/\d{15,}/g, ':id').replace(/[0-9a-f]{32,}/gi, ':hash');
    return `${u.hostname}${p}`;
  } catch {
    return 'invalid-url';
  }
}

function add(details, result) {
  const key = `${details.method} ${normalize(details.url)} -> ${result}`;
  counts.set(key, (counts.get(key) || 0) + 1);
}

function startAudit(ses) {
  ses.webRequest.onCompleted((d) => add(d, d.statusCode));
  ses.webRequest.onErrorOccurred((d) => add(d, d.error)); // сюда попадают и наши блокировки

  const file = path.join(app.getPath('userData'), 'audit.txt');
  // Раз в 20 секунд перезаписываем сводку (асинхронно, чтобы не блокировать main).
  setInterval(() => {
    const lines = [...counts.entries()].sort((a, b) => b[1] - a[1]).map(([k, n]) => `${String(n).padStart(5)}  ${k}`);
    fs.writeFile(file, lines.join('\n') + '\n', () => {});
  }, 20_000).unref();
}

module.exports = { startAudit };
