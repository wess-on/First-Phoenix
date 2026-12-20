// Блокировка телеметрии в официальном Discord через перехват запросов по CDP (домен Fetch).
// Файлы Discord не меняются: мы только говорим окну «эти запросы приостанови и отмени».
// Маски — простые шаблоны CDP, '*' заменяет любой текст.
const PATTERNS = [
  '*://*/api/*/science*',   // основная аналитика Discord
  '*://*/api/*/metrics*',   // метрики (в том числе metrics/v2)
  '*://sentry.io/*',        // отчёты об ошибках Sentry
  '*://*.sentry.io/*',
  '*://*.sentry-cdn.com/*',
];

let blocked = 0;

async function install(session, log) {
  await session.send('Fetch.enable', {
    patterns: PATTERNS.map((urlPattern) => ({ urlPattern, requestStage: 'Request' })),
  });

  // Каждый перехваченный запрос обязательно нужно либо продолжить, либо отменить,
  // иначе он «зависнет». Мы отменяем: страница получает обычную сетевую ошибку.
  session.on('Fetch.requestPaused', ({ requestId, request }) => {
    blocked += 1;
    if (blocked <= 10) log(`[telemetry] #${blocked} blocked ${request.method} ${request.url}`);
    session.send('Fetch.failRequest', { requestId, errorReason: 'BlockedByClient' }).catch(() => {});
  });
}

// Сводка для лога: сколько всего заблокировано.
function stats() {
  return blocked;
}

module.exports = { install, stats, PATTERNS };
