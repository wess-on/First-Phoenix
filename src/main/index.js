// Точка входа main-процесса.
// Здесь сознательно НЕТ вызова crashReporter.start(): без него Electron
// не собирает и не отправляет crash-дампы. Не добавляйте его.
const { app, session } = require('electron');
const { createMainWindow } = require('./window');
const { installTelemetryBlocker } = require('./telemetry');
const { initThemes } = require('./themes');
const { log } = require('./log');
const { startAudit } = require('./audit');
const { initSettings } = require('./settings');

// Флаги Chromium нужно выставлять ДО готовности приложения.
// low-end-device-mode — режим Chromium для слабых устройств: меньше кэшей и
// процессов, ниже расход RAM. Влияние на плавность проверяем замерами (npm run metrics).
app.commandLine.appendSwitch('enable-low-end-device-mode');

// Только один экземпляр: второй запуск просто фокусирует первое окно.
if (!app.requestSingleInstanceLock()) {
  app.quit();
} else {
  let mainWindow = null;

  app.on('second-instance', () => {
    if (!mainWindow) return;
    if (mainWindow.isMinimized()) mainWindow.restore();
    mainWindow.focus();
  });

  app.whenReady().then(() => {
    const ses = session.defaultSession;

    // Блокировка телеметрии вешается на сессию ДО создания окна,
    // чтобы не пропустить самые первые запросы.
    installTelemetryBlocker(ses);
    initSettings(); // IPC-обработчики должны быть готовы до загрузки страницы
    if (process.argv.includes('--audit')) startAudit(ses);

    mainWindow = createMainWindow(ses);
    initThemes(mainWindow);

    if (process.argv.includes('--metrics')) startMetricsLog();
  });

  // Явно сбрасываем на диск localStorage и cookies перед выходом, чтобы сессия Discord
  // (вход в аккаунт) гарантированно сохранялась между запусками.
  app.on('before-quit', () => {
    session.defaultSession.flushStorageData();
    session.defaultSession.cookies.flushStore().catch(() => {});
  });

  app.on('window-all-closed', () => app.quit());
}

// Простой замер памяти: раз в 15 секунд печатаем RAM по процессам (в МБ).
// workingSetSize приходит в КБ.
function startMetricsLog() {
  setInterval(() => {
    const metrics = app.getAppMetrics();
    const total = metrics.reduce((s, m) => s + m.memory.workingSetSize, 0);
    const rows = metrics.map(
      (m) => `${m.type}${m.name ? '(' + m.name + ')' : ''}: ${(m.memory.workingSetSize / 1024).toFixed(0)} МБ`
    );
    log('metrics', `всего ${(total / 1024).toFixed(0)} МБ | ${rows.join(' | ')}`);
  }, 15000);
}
