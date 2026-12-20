// Блокировка телеметрии на уровне сетевых запросов Electron.
// Hosts-файл тут не помогает: /api/*/science идёт на сам discord.com.
//
// Маски — формат Chrome match patterns: '*' в хосте и пути заменяет любой текст.
const BLOCKED_PATTERNS = [
  '*://*/api/*/science',   // основная аналитика Discord
  '*://*/api/*/science/*',
  '*://*/api/*/metrics',  // метрики
  '*://*/api/*/metrics/*',
  '*://*.sentry.io/*',    // отчёты об ошибках Sentry
  '*://sentry.io/*',
  '*://*.sentry-cdn.com/*',
];

const { log } = require('./log');

// Клиент повторяет отправку заблокированной аналитики примерно раз в секунду,
// поэтому в лог пишем только первые запросы, а дальше — сводку раз в минуту.
const LOG_FIRST = 10;
const SUMMARY_INTERVAL_MS = 60_000;

let blockedCount = 0;
let lastReported = 0;

function installTelemetryBlocker(ses) {
  // ВАЖНО: на событие onBeforeRequest в одной сессии работает только ОДИН обработчик.
  // Если понадобится ещё логика на этом событии — добавляйте её сюда же.
  ses.webRequest.onBeforeRequest({ urls: BLOCKED_PATTERNS }, (details, callback) => {
    blockedCount += 1;
    if (blockedCount <= LOG_FIRST) {
      log('telemetry', `#${blockedCount} blocked ${details.method} ${details.url}`);
    }
    callback({ cancel: true });
  });

  setInterval(() => {
    if (blockedCount > lastReported) {
      log('telemetry', `всего заблокировано ${blockedCount} (+${blockedCount - lastReported} за минуту)`);
      lastReported = blockedCount;
    }
  }, SUMMARY_INTERVAL_MS).unref();
}

module.exports = { installTelemetryBlocker };
