// Лаунчер для ОФИЦИАЛЬНОГО клиента Discord. Файлы Discord не изменяются.
//
// Как работает:
//   1. Запускает установленный Discord.exe в режиме отладки. По умолчанию через pipe
//      (--remote-debugging-pipe): открытого порта нет, подключиться может только этот лаунчер.
//      Если ваша версия Discord pipe не поддерживает, лаунчер переходит на порт 127.0.0.1.
//   2. Подключается к окну Discord по протоколу DevTools (CDP).
//   3. Вставляет в страницу заглушку аналитики (inject/stub.js), тему и панель настроек
//      (inject/panel.js), блокирует запросы телеметрии (telemetry.js) и по желанию ведёт аудит.
//
// Запуск:   npm run discord          (Discord перед этим нужно полностью закрыть, в том числе в трее)
// Аудит:    npm run discord:audit    (отчёт: launcher-data/audit.txt)
// Без окна: ярлык из  npm run shortcut  (см. launcher/install.js)
// Флаги:    --port-mode (сразу через порт), --audit, --hidden (без консоли, ошибки окном),
//           --attach --port N (подключиться к уже открытому порту, для тестов)
const fs = require('fs');
const path = require('path');
const { spawn, execFile, execFileSync } = require('child_process');
const { CdpConnection, connectWsSession } = require('./cdp');
const telemetry = require('./telemetry');
const audit = require('./audit');
const { createManager } = require('./plugins');
const icons = require('./icons');
const { startSplash } = require('./splash');
const { createStartupGate } = require('./startup-gate');
let splash = null;
let startupGate = null;
const configuredPages = new WeakSet();
const initializedPages = new WeakSet();
const PRESET_STYLES = require('../src/shared/presets');
const { DEFAULTS, PROFILE_KEYS, PROFILE_NAME, sanitize, sanitizeServerThemes, sanitizeProfiles } = require('../src/shared/schema');

const ROOT = path.join(__dirname, '..');
const THEMES_DIR = path.join(ROOT, 'themes');
const CONFIG_PATH = path.join(ROOT, 'config.json');
// Настройки, обои, отчёты, лог (папка в .gitignore). LSS_DATA_DIR нужен для тестов.
const DATA_DIR = process.env.LSS_DATA_DIR || path.join(ROOT, 'launcher-data');
// Порядок важен: заглушка, рантайм плагинов (его использует панель), панель.
const PAGE_SOURCE = ['stub.js', 'plugins.js', 'panel.js']
  .map((f) => fs.readFileSync(path.join(__dirname, 'inject', f), 'utf8')).join('\n');

const args = process.argv.slice(2);
const attachOnly = args.includes('--attach');
const portMode = args.includes('--port-mode') || attachOnly;
const auditMode = args.includes('--audit');
const cpuProfileMode = args.includes('--cpu-profile');
const hidden = args.includes('--hidden');
const startMinimized = args.includes('--minimized'); // автозапуск: оставить Discord в трее, окно не разворачивать
const pluginsOff = args.includes('--plugins-off'); // безопасный режим: плагины не запускаются вовсе
const port = Number(args[args.indexOf('--port') + 1]) || 9222;
// Дополнительные аргументы запуска (нужны для тестов с другим приложением).
const extraArgs = JSON.parse(process.env.LSS_EXTRA_ARGS || '[]');

// ---------- Лог и сообщения ----------

fs.mkdirSync(DATA_DIR, { recursive: true });
const LOG_FILE = path.join(DATA_DIR, 'launcher.log');

function log(msg) {
  const line = `${new Date().toLocaleString()} ${msg}`;
  // Синхронно: записи вроде «Discord закрыт» пишутся прямо перед выходом процесса и иначе терялись. Строк мало.
  try { fs.appendFileSync(LOG_FILE, line + '\n'); } catch { /* лог не критичен */ }
  if (!hidden) console.log(line);
}

// В скрытом режиме консоли нет, поэтому важные ошибки показываем окном Windows или уведомлением Linux.
function notify(message) {
  log(message);
  if (!hidden) return;
  if (process.platform === 'win32') {
    const text = message.replace(/'/g, "''");
    spawn('powershell', ['-NoProfile', '-WindowStyle', 'Hidden', '-Command',
      `Add-Type -AssemblyName PresentationFramework; [System.Windows.MessageBox]::Show('${text}', 'Discord (custom)') | Out-Null`],
    { detached: true, stdio: 'ignore', windowsHide: true }).unref();
  } else if (process.platform === 'linux') {
    spawn('notify-send', ['-a', 'Discord (custom)', 'Discord (custom)', message], { detached: true, stdio: 'ignore' }).unref();
  }
}

// ---------- Один экземпляр лаунчера ----------

const LOCK_FILE = path.join(DATA_DIR, 'launcher.pid');

function acquireLock() {
  try {
    const pid = Number(fs.readFileSync(LOCK_FILE, 'utf8'));
    if (pid && pid !== process.pid) {
      let alive = false;
      try { process.kill(pid, 0); alive = true; } catch { /* процесса нет: файл устарел */ }
      if (alive && isDiscordRunning()) {
        // Работающий лаунчер при работающем Discord: фокусируем окно.
        fs.appendFileSync(LOG_FILE, new Date().toLocaleString() + ' лаунчер уже запущен (PID ' + pid + '), фокусируем окно\n');
        if (process.platform === 'linux') {
          if (process.env.HYPRLAND_INSTANCE_SIGNATURE || process.env.DESKTOP_SESSION === 'hyprland') {
            execFile('hyprctl', ['dispatch', 'hl.dsp.workspace.toggle_special("discord")'], () => {});
          } else {
            execFile('wmctrl', ['-x', '-a', 'discord'], () => {});
          }
        }
        process.exit(0);
        return 'wait';
      }
      // Старый лаунчер жив, а Discord уже закрыт (он завис без дела): не блокируем новый запуск.
      if (alive) fs.appendFileSync(LOG_FILE, new Date().toLocaleString() + ' старый лаунчер (PID ' + pid + ') без Discord: запускаемся рядом\n');
    }
  } catch { /* файла нет */ }
  fs.writeFileSync(LOCK_FILE, String(process.pid));
  process.on('exit', () => { try { fs.rmSync(LOCK_FILE, { force: true }); } catch { /* уже удалён */ } });
}

// ---------- Хранилище (настройки и обои) ----------

const SETTINGS_FILE = path.join(DATA_DIR, 'settings.json');
const WALLPAPER_FILE = path.join(DATA_DIR, 'wallpaper.jpg');
const DATA_URL_PREFIX = 'data:image/jpeg;base64,';
const MAX_WALLPAPER_CHARS = 8_000_000; // ~6 МБ картинки: страница — недоверенная сторона

let settings = { ...DEFAULTS };
try {
  settings = { ...DEFAULTS, ...sanitize(JSON.parse(fs.readFileSync(SETTINGS_FILE, 'utf8'))) };
} catch { /* файла ещё нет — значения по умолчанию */ }

let saveTimer = null;
function scheduleSave() {
  clearTimeout(saveTimer);
  saveTimer = setTimeout(() => fs.writeFile(SETTINGS_FILE, JSON.stringify(settings, null, 2), () => {}), 300);
}

function readWallpaper() {
  if (!settings.wallpaper) return null;
  try {
    return DATA_URL_PREFIX + fs.readFileSync(WALLPAPER_FILE).toString('base64');
  } catch {
    return null;
  }
}

// ---------- Автозапуск вместе с системой ----------
// Включается ярлыком в папке автозагрузки (Windows) или ~/.config/autostart (Linux); делает его install.js.
const STARTUP_FILE = process.platform === 'win32'
  ? path.join(process.env.LSS_SHORTCUT_DIR ? path.join(process.env.LSS_SHORTCUT_DIR, 'Startup') : path.join(process.env.APPDATA || '', 'Microsoft', 'Windows', 'Start Menu', 'Programs', 'Startup'), 'Discord (custom).lnk')
  : path.join(process.env.LSS_SHORTCUT_DIR ? path.join(process.env.LSS_SHORTCUT_DIR, 'autostart') : path.join(process.env.HOME || '', '.config', 'autostart'), 'discord-custom.desktop');

const autostartOn = () => fs.existsSync(STARTUP_FILE);

// ---------- Значок ярлыков ----------
// Выбор стиля значка в панели: рисуем .ico/.png и меняем значок у существующих ярлыков.
let desktopDir = null;
function shortcutFiles() {
  if (process.platform === 'win32') {
    const name = 'Discord (custom).lnk';
    if (process.env.LSS_SHORTCUT_DIR) return [path.join(process.env.LSS_SHORTCUT_DIR, 'Desktop', name), STARTUP_FILE];
    if (!desktopDir) desktopDir = execFileSync('powershell', ['-NoProfile', '-Command', "[Environment]::GetFolderPath('Desktop')"], { windowsHide: true }).toString().trim();
    return [path.join(desktopDir, name), STARTUP_FILE];
  } else {
    const name = 'discord-custom.desktop';
    const dDir = process.env.LSS_SHORTCUT_DIR ? path.join(process.env.LSS_SHORTCUT_DIR, 'Desktop') : path.join(process.env.HOME || '', 'Desktop');
    const appDir = process.env.LSS_SHORTCUT_DIR ? path.join(process.env.LSS_SHORTCUT_DIR, 'applications') : path.join(process.env.HOME || '', '.local', 'share', 'applications');
    return [path.join(dDir, name), path.join(appDir, name), STARTUP_FILE];
  }
}

async function applyShortcutIcon(session, id) {
  try {
    const loc = await icons.location(DATA_DIR, id);
    const n = await icons.applyToShortcuts(shortcutFiles(), loc);
    log('значок ярлыков: ' + id + ' (ярлыков обновлено: ' + n + ')');
    tellPage(session, 'notify', n ? 'Значок ярлыков изменён.' : 'Значок выбран, но ярлыков нет: создайте их командой npm run shortcut');
  } catch (e) {
    log('значок ярлыков: ошибка ' + e.message);
    tellPage(session, 'notify', 'Не удалось сменить значок: ' + e.message.split('\n')[0].slice(0, 120));
  }
}

// ---------- Плагины ----------
// Папка plugins/ в корне проекта (LSS_PLUGINS_DIR нужен для тестов). Подробности: docs/PLUGINS.md.

const PLUGINS_DIR = process.env.LSS_PLUGINS_DIR || path.join(ROOT, 'plugins');
const plugins = createManager({ dir: PLUGINS_DIR, stateFile: path.join(DATA_DIR, 'plugins.json'), log });

function tellPlugins(session, method, argsText) {
  session.send('Runtime.evaluate', { expression: 'window.__lssPlugins && window.__lssPlugins.' + method + '(' + argsText + ')' }).catch(() => {});
}

// Запустить плагин в окне. Код подставляется в функцию-обёртку; у каждого плагина свой Runtime.evaluate,
// поэтому синтаксическая ошибка в одном не мешает остальным.
async function startPlugin(session, id) {
  const run = plugins.startInfo(id);
  if (!run) return;
  const expr = 'window.__lssPlugins && window.__lssPlugins.start(' + JSON.stringify(run.info)
    + ', function (api) { "use strict";\n' + run.code + '\n})';
  try {
    const res = await session.send('Runtime.evaluate', { expression: expr });
    if (res && res.exceptionDetails) {
      const d = res.exceptionDetails;
      const text = String((d.exception && d.exception.description) || d.text).split('\n')[0].slice(0, 200);
      log('плагин ' + id + ': ошибка запуска: ' + text);
      tellPlugins(session, 'fail', JSON.stringify(id) + ', ' + JSON.stringify('ошибка запуска: ' + text));
    }
  } catch (e) { log('плагин ' + id + ': ' + e.message); }
}

const pushPluginList = (session) => tellPlugins(session, 'setList', JSON.stringify(plugins.list()));

// ---------- Тема ----------

function readThemeCss() {
  try {
    const name = JSON.parse(fs.readFileSync(CONFIG_PATH, 'utf8')).theme;
    if (!name) return '';
    // path.basename защищает от выхода за пределы themes/ (например "../../x")
    return fs.readFileSync(path.join(THEMES_DIR, path.basename(name)), 'utf8');
  } catch {
    return '';
  }
}

// ---------- Поиск и запуск Discord ----------

function findDiscordExe() {
  if (process.env.DISCORD_PATH) return process.env.DISCORD_PATH;
  if (process.platform === 'win32') {
    const base = path.join(process.env.LOCALAPPDATA || '', 'Discord');
    const versions = fs.readdirSync(base)
      .filter((d) => /^app-\d+(\.\d+)*$/.test(d))
      .sort((a, b) => a.localeCompare(b, undefined, { numeric: true }));
    if (!versions.length) throw new Error('В ' + base + ' не найдено папок app-*');
    return path.join(base, versions[versions.length - 1], 'Discord.exe');
  } else if (process.platform === 'linux') {
    const candidates = [
      path.join(process.env.HOME || '', '.config', 'discord', 'Discord'),
      '/usr/bin/discord',
      '/usr/share/discord/Discord',
      '/opt/discord/Discord',
      '/opt/Discord/Discord',
    ];
    for (const c of candidates) {
      try {
        if (fs.existsSync(c)) return c;
      } catch { /* skip */ }
    }
    try {
      const p = execFileSync('which', ['discord']).toString().trim();
      if (p) return p;
    } catch { /* skip */ }
    throw new Error('Discord не найден. Укажите путь в переменной окружения DISCORD_PATH.');
  }
  throw new Error('Платформа ' + process.platform + ' пока не поддерживается.');
}

function isDiscordRunning() {
  if (process.env.DISCORD_PATH) return false; // в тестах другое приложение
  try {
    if (process.platform === 'win32') {
      return execFileSync('tasklist', ['/FI', 'IMAGENAME eq Discord.exe', '/NH']).toString().includes('Discord.exe');
    } else if (process.platform === 'linux') {
      try {
        execFileSync('pgrep', ['-x', 'Discord'], { stdio: 'ignore' });
        return true;
      } catch {
        try {
          execFileSync('pgrep', ['-x', 'discord'], { stdio: 'ignore' });
          return true;
        } catch {
          return false;
        }
      }
    }
    return false;
  } catch {
    return false;
  }
}

// Завершает ТОЛЬКО процесс, который запустил этот лаунчер (вместе с его дочерними).
function killOwnChild(child) {
  try {
    if (process.platform === 'win32') {
      execFileSync('taskkill', ['/PID', String(child.pid), '/T', '/F'], { stdio: 'ignore' });
    } else {
      try { process.kill(-child.pid, 'SIGKILL'); } catch { child.kill('SIGKILL'); }
    }
  } catch { /* уже завершён */ }
}

// ---------- Настройка окна Discord (общая для обоих режимов) ----------

const sessions = new Set();
let stubbedInPage = 0;

// Выводит главное окно Discord на экран. Discord запоминает «свёрнут в трей» в своём settings.json (IS_MINIMIZED)
// и при следующем запуске стартует в трее. Файлы Discord мы не меняем: окно разворачивается средствами Windows
// (launcher/showwin.ps1, только окна процесса Discord, запущенного этим лаунчером) или средствами Linux/Hyprland.
// Команды DevTools для этого не подходят: в Electron нет Browser.getWindowForTarget. Для автозапуска (--minimized) этого не делаем.
let shownOnce = false;
let discordPid = 0;                      // главный процесс Discord, запущенный этим лаунчером
let discordChild = null;
let hiddenForSplash = false;
let readySession = null;
let quitRequested = false;
// Команда виджета завершает только Discord, запущенный этим экземпляром лаунчера.
if (process.platform === 'linux') process.on('SIGUSR2', () => {
  if (!discordChild || discordChild.exitCode !== null || discordChild.signalCode !== null || !discordChild.pid) {
    log('команда выхода: собственный процесс Discord уже завершён');
    return;
  }
  try {
    log('команда выхода из виджета: завершаем собственный Discord');
    quitRequested = true;
    discordChild.kill('SIGTERM');
  } catch (err) { log('команда выхода: ' + err.message); }
});
// Окно у Discord появляется не сразу (после загрузки), а при запуске из скрытого ярлыка оно к тому же стартует
// скрытым (дочерний процесс наследует «скрытый» режим запуска), поэтому повторяем показ каждые 2,5 с, пока окно
// не станет видимым (до ~30 с). Если пользователь за это время сам свернул окно, повтор его вернёт: это редкость.
function showWindow(attempt = 1, onShown = () => {}) {
  if (!discordPid) { onShown(); return; }
  if (process.platform === 'win32') {
    execFile('powershell', ['-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', path.join(__dirname, 'showwin.ps1'), '-ProcId', String(discordPid)],
      { windowsHide: true }, (err, out) => {
        const visible = !err && Number(String(out).trim()) > 0;
        if (visible) { log('окно выведено на экран (попытка ' + attempt + ')'); onShown(); return; }
        if (attempt < 12) setTimeout(() => showWindow(attempt + 1, onShown), 2500);
        else { log(err ? 'не удалось вывести окно на экран: ' + err.message : 'окно Discord не появилось за 30 с (откройте его из трея)'); onShown(); }
      });
  } else if (process.platform === 'linux') {
    if (process.env.HYPRLAND_INSTANCE_SIGNATURE || process.env.DESKTOP_SESSION === 'hyprland') {
      const revealWorkspace = () => execFile('hyprctl', ['-j', 'monitors'], (err, out) => {
        try {
          const monitors = JSON.parse(out);
          if (monitors.some((m) => (m.specialWorkspace || m.activeSpecialWorkspace || {}).name === 'special:discord')) { onShown(); return; }
        } catch { /* если состояние недоступно, пробуем обычный показ */ }
        execFile('hyprctl', ['dispatch', 'hl.dsp.workspace.toggle_special("discord")'], (showErr) => {
          if (!showErr) log('окно сфокусировано через hyprctl');
          onShown();
        });
      });
      revealWorkspace();
    } else {
      execFile('wmctrl', ['-x', '-a', 'discord'], (err) => {
        if (err) execFile('xdotool', ['search', '--class', 'discord', 'windowactivate'], () => onShown());
        else onShown();
      });
    }
  }
}

// Шторка Discord может остаться открытой после прошлого запуска. Закрываем только её,
// чтобы промежуточные окна не появились поверх заставки.
function hideDiscordWorkspace() {
  if (process.platform !== 'linux' || !(process.env.HYPRLAND_INSTANCE_SIGNATURE || process.env.DESKTOP_SESSION === 'hyprland')) return Promise.resolve();
  return new Promise((resolve) => {
    execFile('hyprctl', ['-j', 'monitors'], { timeout: 2000 }, (err, out) => {
      if (err) { log('не удалось проверить шторку Discord: ' + err.message); resolve(); return; }
      try {
        if (!JSON.parse(out).some((m) => (m.specialWorkspace || m.activeSpecialWorkspace || {}).name === 'special:discord')) { resolve(); return; }
      } catch { resolve(); return; }
      execFile('hyprctl', ['dispatch', 'hl.dsp.workspace.toggle_special("discord")'], { timeout: 2000 }, () => resolve());
    });
  });
}

async function showReadyWindow(revealWorkspace = true) {
  if (startMinimized || shownOnce) return;
  shownOnce = true;
  const targetSession = readySession || sessions.values().next().value;
  if (hiddenForSplash && targetSession) {
    hiddenForSplash = false;
    let timer;
    try {
      // Discord сам показывает главное окно через свой штатный IPC, без запуска второй копии.
      const result = await Promise.race([
        targetSession.send('Runtime.evaluate', {
          expression: '(async () => { if (typeof window.DiscordNative?.window?.focus !== "function") return false; await window.DiscordNative.window.focus(); return true; })()',
          awaitPromise: true,
          returnByValue: true,
        }),
        new Promise((_, reject) => { timer = setTimeout(() => reject(new Error('тайм-аут показа окна')), 3000); }),
      ]);
      if (!result.result || result.result.value !== true) throw new Error('штатный показ окна недоступен');
    } catch (err) { notify('Не удалось показать окно Discord: ' + err.message + '. Откройте его через значок в трее.'); }
    finally { clearTimeout(timer); }
  }
  if (revealWorkspace) showWindow();
}

function pageReadyIfConfigured(session) {
  if (configuredPages.has(session) && initializedPages.has(session)) {
    readySession = session;
    if (startupGate) startupGate.ready();
  }
}

async function setupPage(session, label) {
  sessions.add(session);
  session.onClose(() => sessions.delete(session));

  // Сообщения от страницы (панель настроек) приходят через привязку lssBridge.
  session.on('Runtime.bindingCalled', ({ name, payload }) => {
    if (name === 'lssBridge') handleMessage(session, payload);
  });

  await session.send('Runtime.enable');
  await session.send('Runtime.addBinding', { name: 'lssBridge' });
  await session.send('Page.enable');
  // Заглушка и панель запускаются в каждом новом документе (перезагрузка, переход) до скриптов Discord…
  await session.send('Page.addScriptToEvaluateOnNewDocument', { source: PAGE_SOURCE });
  // …и сразу в уже открытом документе.
  await session.send('Runtime.evaluate', { expression: PAGE_SOURCE });
  await telemetry.install(session, log);
  configuredPages.add(session);
  pageReadyIfConfigured(session);
  if (auditMode) {
    audit.install(session, log, DATA_DIR, () => ({ stubbed: stubbedInPage, blocked: telemetry.stats() }));
  }
  if (cpuProfileMode) {
    // Одноразовый профиль без содержимого страниц, сообщений и адресов в отчёте.
    setTimeout(async () => {
      try {
        await session.send('Profiler.enable');
        await session.send('Profiler.start');
        await new Promise((resolve) => setTimeout(resolve, 10000));
        const { profile } = await session.send('Profiler.stop');
        await session.send('Profiler.disable');
        const byId = new Map(profile.nodes.map((n) => [n.id, n]));
        const counts = new Map();
        for (const id of profile.samples || []) {
          const frame = byId.get(id)?.callFrame;
          if (!frame) continue;
          const source = frame.url ? (frame.url.startsWith('https://discord.com/') ? 'Discord' : 'другой скрипт') : 'без имени';
          const name = (frame.functionName || '(анонимная)').replace(/[^\p{L}\p{N}_.$<> -]/gu, '').slice(0, 80);
          const key = `${source}: ${name}`;
          counts.set(key, (counts.get(key) || 0) + 1);
        }
        const total = (profile.samples || []).length;
        log(`[CPU-профиль] ${total} выборок за 10 секунд`);
        for (const [name, count] of [...counts].sort((a, b) => b[1] - a[1]).slice(0, 15)) {
          log(`[CPU-профиль] ${count} ${name}`);
        }
      } catch (e) { log('[CPU-профиль] ошибка: ' + e.message); }
    }, 15000);
  }
  log(`подключено к окну: ${label}`);
  if (!startupGate) { if (!readySession) readySession = session; void showReadyWindow(); }
}

// Отправить окну актуальные настройки целиком (после применения набора, импорта).
function pushSettings(session) {
  session.send('Runtime.evaluate', { expression: 'window.__lss && window.__lss.applyExternal(' + JSON.stringify(settings) + ')' }).catch(() => {});
}

// Короткое сообщение для строки состояния в панели (например, «Набор сохранён»).
function tellPage(session, method, text) {
  session.send('Runtime.evaluate', { expression: `window.__lss && window.__lss.${method}(${JSON.stringify(String(text))})` }).catch(() => {});
}

// Обработка сообщений страницы. Все значения проверяются здесь, а не на доверии к странице.
function handleMessage(session, raw) {
  let msg;
  try { msg = JSON.parse(raw); } catch { return; }

  switch (msg.type) {
    case 'ready':
      initializedPages.add(session);
      pageReadyIfConfigured(session);
      break;
    case 'hello':
      session.send('Runtime.evaluate', {
        expression: 'window.__lss && window.__lss.init(' + JSON.stringify({
          settings, defaults: DEFAULTS, presets: PRESET_STYLES, wallpaper: readWallpaper(), themeCss: readThemeCss(), autostart: autostartOn(),
        }) + ')',
      }).catch(() => {});
      pushPluginList(session);
      if (!pluginsOff) for (const id of plugins.ids()) startPlugin(session, id);
      break;
    case 'autostart': {
      // Переключатель «Запускать вместе с системой»: создаёт или убирает ярлык автозапуска.
      const flag = msg.enabled === true ? '--startup' : '--startup-off';
      execFile(process.execPath, [path.join(__dirname, 'install.js'), flag], { windowsHide: true }, (err) => {
        log('автозапуск: ' + (err ? 'ошибка ' + err.message : (autostartOn() ? 'включён' : 'выключен')));
        for (const s of sessions) tellPage(s, 'setAutostart', autostartOn());
      });
      break;
    }
    case 'plugin:list':
      pushPluginList(session);
      break;
    case 'plugin:enable': {
      const id = String(msg.id);
      if (pluginsOff || !plugins.setEnabled(id, msg.enabled === true)) return;
      for (const s of sessions) {
        if (msg.enabled === true) startPlugin(s, id); else tellPlugins(s, 'stop', JSON.stringify(id));
        pushPluginList(s);
      }
      log('плагин ' + id + (msg.enabled === true ? ': включён' : ': выключен'));
      break;
    }
    case 'plugin:reload': {
      // Кнопка «Перезагрузить»: запомнить новые файлы как одобренные и запустить заново.
      const id = String(msg.id);
      if (pluginsOff || !plugins.approve(id)) return;
      for (const s of sessions) { startPlugin(s, id); pushPluginList(s); }
      log('плагин ' + id + ': перезагружен, новые файлы приняты');
      break;
    }
    case 'plugin:storage':
      plugins.setValue(String(msg.id), String(msg.key), msg.value);
      break;
    case 'plugin:error':
      log('плагин ' + String(msg.id).slice(0, 32) + ': ' + String(msg.text).slice(0, 300));
      break;
    case 'plugin:openDir': {
      fs.mkdirSync(PLUGINS_DIR, { recursive: true });
      const opener = process.platform === 'win32' ? 'explorer.exe' : (process.platform === 'darwin' ? 'open' : 'xdg-open');
      spawn(opener, [PLUGINS_DIR], { detached: true, stdio: 'ignore' }).unref();
      break;
    }
    case 'stub':
      if (Number.isInteger(msg.count) && msg.count >= 0) stubbedInPage = msg.count;
      break;
    case 'profile:save': {
      // Набор настроек = снимок ТЕКУЩИХ настроек из памяти лаунчера (он их и хранит).
      const name = String(msg.name || '').trim();
      if (!PROFILE_NAME.test(name)) { tellPage(session, 'notify', 'Название: до 24 символов, буквы, цифры, пробел . _ -'); return; }
      if (!settings.profiles[name] && Object.keys(settings.profiles).length >= 20) { tellPage(session, 'notify', 'Можно хранить не больше 20 наборов'); return; }
      const snapshot = {};
      for (const key of PROFILE_KEYS) snapshot[key] = settings[key];
      if (settings.font !== 'custom') snapshot.font = settings.font; // шрифт из файла в набор не кладём
      settings = { ...settings, profiles: { ...settings.profiles, [name]: snapshot } };
      scheduleSave();
      pushSettings(session);
      tellPage(session, 'notify', 'Набор «' + name + '» сохранён');
      break;
    }
    case 'profile:load': {
      const found = settings.profiles[String(msg.name)];
      if (!found) return;
      settings = { ...settings, ...found };
      scheduleSave();
      pushSettings(session);
      tellPage(session, 'notify', 'Набор «' + msg.name + '» применён');
      break;
    }
    case 'profile:delete': {
      const next = { ...settings.profiles };
      delete next[String(msg.name)];
      settings = { ...settings, profiles: next };
      scheduleSave();
      pushSettings(session);
      break;
    }
    case 'export': {
      // Файл с настройками для переноса: без картинок, живых обоев и шрифта (они лежат отдельно).
      const data = { ...settings, wallpaper: false, liveWallpaper: false, font: settings.font === 'custom' ? 'discord' : settings.font };
      const dir = path.join(DATA_DIR, 'export');
      fs.mkdirSync(dir, { recursive: true });
      // Местное время в имени файла (toISOString даёт время по Гринвичу и сбивает с толку).
      const d = new Date();
      const pad = (n) => String(n).padStart(2, '0');
      const stamp = `${d.getFullYear()}-${pad(d.getMonth() + 1)}-${pad(d.getDate())}-${pad(d.getHours())}-${pad(d.getMinutes())}-${pad(d.getSeconds())}`;
      const file = path.join(dir, `lss-settings-${stamp}.json`);
      fs.writeFile(file, JSON.stringify({ app: 'lss-ds', version: 1, settings: data }, null, 2), (err) => {
        tellPage(session, 'notify', err ? 'Не удалось сохранить файл' : 'Сохранено: ' + file);
        if (!err) log('экспорт настроек: ' + file);
      });
      break;
    }
    case 'import': {
      // Всё, что пришло из файла, проходит ту же проверку, что и обычные настройки.
      const incoming = sanitize(msg.settings && typeof msg.settings === 'object' ? msg.settings : {});
      delete incoming.wallpaper;      // картинки в файл не входят: не включаем то, чего нет
      delete incoming.liveWallpaper;
      if (incoming.font === 'custom') delete incoming.font;
      const count = Object.keys(incoming).length;
      if (!count) { tellPage(session, 'notify', 'В файле нет подходящих настроек'); return; }
      settings = { ...settings, ...incoming };
      scheduleSave();
      pushSettings(session);
      tellPage(session, 'notify', 'Импортировано настроек: ' + count);
      break;
    }
    case 'set': {
      // Темы серверов и наборы меняются только своими сообщениями, не общим 'set'.
      const patch = { ...msg.patch };
      delete patch.serverThemes;
      delete patch.profiles;
      const clean = sanitize(patch);
      const iconChanged = clean.shortcutIcon && clean.shortcutIcon !== settings.shortcutIcon;
      settings = { ...settings, ...clean };
      scheduleSave();
      if (iconChanged) applyShortcutIcon(session, clean.shortcutIcon);
      break;
    }
    case 'serverTheme': {
      // Тема одного сервера: patch — объект настроек или null (убрать тему этого сервера).
      const id = String(msg.id);
      if (!/^(\d{5,25}|dm)$/.test(id)) return;
      const next = { ...settings.serverThemes };
      const clean = msg.patch === null ? {} : sanitizeServerThemes({ [id]: msg.patch });
      if (clean[id]) next[id] = clean[id];
      else delete next[id];
      settings = { ...settings, serverThemes: next };
      scheduleSave();
      break;
    }
    case 'reset':
      settings = { ...DEFAULTS };
      fs.rm(WALLPAPER_FILE, { force: true }, () => {});
      scheduleSave();
      break;
    case 'wallpaper:set': {
      const data = msg.data;
      if (typeof data !== 'string' || !data.startsWith(DATA_URL_PREFIX) || data.length > MAX_WALLPAPER_CHARS) return;
      if (!/^[A-Za-z0-9+/=]+$/.test(data.slice(DATA_URL_PREFIX.length))) return;
      fs.writeFile(WALLPAPER_FILE, Buffer.from(data.slice(DATA_URL_PREFIX.length), 'base64'), () => {});
      settings = { ...settings, wallpaper: true };
      scheduleSave();
      break;
    }
    case 'wallpaper:clear':
      settings = { ...settings, wallpaper: false };
      fs.rm(WALLPAPER_FILE, { force: true }, () => {});
      scheduleSave();
      break;
    case 'diag':
      if (typeof msg.text === 'string' && msg.text.length < 300000) {
        const file = path.join(DATA_DIR, 'ui-report.txt');
        fs.writeFile(file, msg.text, () => log('отчёт диагностики сохранён: ' + file));
      }
      break;
    case 'window:minimize': {
      log('сворачивание окна по клику на минусик');
      if (process.platform === 'linux') {
        if (process.env.HYPRLAND_INSTANCE_SIGNATURE || process.env.DESKTOP_SESSION === 'hyprland') {
          execFile('hyprctl', ['dispatch', 'hl.dsp.workspace.toggle_special("discord")'], (err, out) => {
            log('сворачивание scratchpad: ' + (err ? err.message : (out ? out.trim() : 'ok')));
          });
        } else {
          execFile('xdotool', ['search', '--class', 'discord', 'windowminimize'], () => {});
        }
      }
      break;
    }
  }
}

// Горячая перезагрузка темы: следим за папкой themes/ и config.json.
// fs.watch на Windows шлёт по несколько событий на одно сохранение, поэтому debounce.
function watchTheme() {
  let timer = null;
  const push = () => {
    clearTimeout(timer);
    timer = setTimeout(() => {
      const css = readThemeCss();
      for (const s of sessions) {
        s.send('Runtime.evaluate', { expression: 'window.__lss && window.__lss.setTheme(' + JSON.stringify(css) + ')' }).catch(() => {});
      }
      log('тема обновлена');
    }, 150);
  };
  fs.watch(THEMES_DIR, push);
  fs.watch(ROOT, (_evt, filename) => { if (filename === 'config.json') push(); });
}

// Слежение за settings.json: синхронизирует внешние изменения с памятью лаунчера и открытыми окнами Discord.
function watchSettings() {
  let timer = null;
  const onFileChange = () => {
    clearTimeout(timer);
    timer = setTimeout(() => {
      try {
        if (!fs.existsSync(SETTINGS_FILE)) return;
        const raw = fs.readFileSync(SETTINGS_FILE, 'utf8');
        const parsed = JSON.parse(raw);
        const clean = sanitize(parsed);
        let diff = false;
        for (const [k, v] of Object.entries(clean)) {
          // Вложенные объекты после чтения JSON имеют новые ссылки, даже если их содержимое не изменилось.
          if (v && typeof v === 'object' ? JSON.stringify(settings[k]) !== JSON.stringify(v) : settings[k] !== v) { diff = true; break; }
        }
        if (diff) {
          settings = { ...settings, ...clean };
          for (const s of sessions) pushSettings(s);
          log('настройки синхронизированы из файла settings.json');
        }
      } catch (e) {
        log('ошибка синхронизации settings.json: ' + e.message);
      }
    }, 150);
  };

  try {
    fs.watch(DATA_DIR, (_evt, filename) => {
      if (filename === 'settings.json') onFileChange();
    });
  } catch (e) {
    log('слежение за settings.json не включено: ' + e.message);
  }
}

// Слежение за папкой plugins/: при правке файлов обновляем список и статусы («Файлы изменены»).
// Код изменённого плагина без вашего нажатия «Перезагрузить» не перезапускается (защита от подмены).
function watchPlugins() {
  let timer = null;
  try {
    fs.mkdirSync(PLUGINS_DIR, { recursive: true });
    fs.watch(PLUGINS_DIR, { recursive: true }, () => {
      clearTimeout(timer);
      timer = setTimeout(() => { plugins.scan(); for (const s of sessions) pushPluginList(s); }, 250);
    });
  } catch (e) { log('слежение за plugins/ не включено: ' + e.message); }
}

// Главное окно Discord (в том числе PTB/Canary). Заставки обновления и DevTools пропускаем.
const isDiscordPage = (url) => /^https:\/\/(?:ptb\.|canary\.)?discord\.com\//.test(url);

// ---------- Режим порта ----------

async function getJson(pathname) {
  const res = await fetch(`http://127.0.0.1:${port}${pathname}`);
  return res.json();
}

async function runPort() {
  const attached = new Set();
  let seenOpen = false;
  let closedSince = null;
  for (;;) {
    if (quitRequested) return;
    try {
      const targets = await getJson('/json');
      seenOpen = true;
      closedSince = null;
      for (const t of targets) {
        if (t.type === 'page' && isDiscordPage(t.url) && !attached.has(t.id)) {
          attached.add(t.id);
          try {
            const session = await connectWsSession(t.webSocketDebuggerUrl);
            session.onClose(() => attached.delete(t.id));
            await setupPage(session, t.url);
          } catch (err) {
            attached.delete(t.id);
            log('ошибка подключения: ' + err.message);
          }
        }
      }
    } catch {
      // Порт пропал: Discord закрыт. Даём 10 секунд на случай перезапуска, затем выходим.
      if (seenOpen) {
        closedSince = closedSince || Date.now();
        if (Date.now() - closedSince > 10000) { log('Discord закрыт, лаунчер завершает работу'); return; }
      }
    }
    await new Promise((r) => setTimeout(r, 1500));
  }
}

// ---------- Режим pipe ----------

// Возвращает true, если Discord ответил по pipe; иначе false (тогда нужен порт).
async function runPipe(child) {
  const connection = CdpConnection.fromPipe(child);
  let closed = false;
  const closedPromise = new Promise((resolve) => connection.onClose(() => { closed = true; resolve(); }));

  // Проверка: отвечает ли Discord по pipe. Если нет, версия не поддерживает режим.
  try {
    await Promise.race([
      connection.send('Browser.getVersion'),
      new Promise((_, reject) => setTimeout(() => reject(new Error('нет ответа по pipe')), 12000)),
    ]);
  } catch (err) {
    connection.close();
    log('pipe не сработал: ' + err.message);
    return false;
  }
  log('подключено по pipe: порта отладки нет');

  const attached = new Set();
  const consider = async (info) => {
    if (info.type !== 'page' || !isDiscordPage(info.url) || attached.has(info.targetId)) return;
    attached.add(info.targetId);
    try {
      const { sessionId } = await connection.send('Target.attachToTarget', { targetId: info.targetId, flatten: true });
      await setupPage(connection.session(sessionId), info.url);
    } catch (err) {
      attached.delete(info.targetId);
      log('ошибка подключения к окну: ' + err.message);
    }
  };
  connection.on('Target.targetCreated', ({ targetInfo }) => consider(targetInfo));
  connection.on('Target.targetInfoChanged', ({ targetInfo }) => consider(targetInfo));
  connection.on('Target.targetDestroyed', ({ targetId }) => attached.delete(targetId));
  await connection.send('Target.setDiscoverTargets', { discover: true });
  const { targetInfos } = await connection.send('Target.getTargets');
  targetInfos.forEach(consider);

  // Pipe может не закрыться, если процесс Discord завершился иначе (ярлык не запускался бы заново, пока висит лаунчер):
  // после выхода дочернего процесса раз в 3 с проверяем, остался ли Discord, и при двух пустых проверках завершаемся.
  child.once('exit', async () => {
    let empty = 0;
    while (!closed && empty < 2) {
      await new Promise((r) => setTimeout(r, 3000));
      empty = isDiscordRunning() ? 0 : empty + 1;
    }
    connection.close();
  });
  await closedPromise;
  log('Discord закрыт, лаунчер завершает работу');
  return true;
}

// ---------- Запуск ----------

async function main() {
  if (require('../phoenix/display/route').usePhoenix(args)) {
    if (auditMode || cpuProfileMode) throw Error('Аудит CDP и профилирование доступны только в Classic');
    const child=require('../phoenix/display/engine').launch(args);
    if (child) await new Promise(resolve=>child.once('close',resolve));
    return;
  }
  if (acquireLock() === 'wait') return new Promise(() => {}); // сообщение показано, процесс выйдет сам через 1,5 с
  watchTheme();
  watchPlugins();
  watchSettings();

  if (attachOnly) {
    log(`подключение к уже открытому порту ${port}`);
    await runPort();
    return;
  }

  if (isDiscordRunning()) {
    if (process.platform === 'linux') {
      if (process.env.HYPRLAND_INSTANCE_SIGNATURE || process.env.DESKTOP_SESSION === 'hyprland') {
        execFile('hyprctl', ['dispatch', 'hl.dsp.workspace.toggle_special("discord")'], () => {});
      }
    }
    notify('Discord уже запущен. Закройте его полностью (значок в трее → «Выйти») и запустите снова: '
      + 'без этого лаунчер не сможет подключиться.');
    process.exitCode = 1;
    return;
  }

  const exe = findDiscordExe();
  const cwd = path.dirname(exe);
  if (settings.splashEnabled && !startMinimized) {
    splash = startSplash(settings, log, () => { if (startupGate) startupGate.unavailable(); });
    if (splash && !(await splash.ready)) { splash = null; }
    if (splash) startupGate = createStartupGate({ onReveal: (reason) => {
      if (reason === 'timeout') log('заставка: ожидание оформления истекло, показываем окно');
      startupGate = null;
      const finishSplash = () => { if (splash) { splash.finish(); splash = null; } };
      if (sessions.size) void showReadyWindow(false).finally(() => {
        const revealSession = readySession || sessions.values().next().value;
        if (revealSession) revealSession.send('Runtime.evaluate', { expression: 'window.__lss && window.__lss.prepareReveal()' }).catch(() => {});
        finishSplash();
        // Не открываем шторку, пока отдельное окно заставки ещё закрывается и меняет фокус.
        setTimeout(() => {
          if (quitRequested || !discordChild || discordChild.exitCode !== null || discordChild.signalCode !== null) return;
          let played = false;
          const playReveal = () => {
            if (played) return;
            played = true;
            if (revealSession) revealSession.send('Runtime.evaluate', { expression: 'window.__lss && window.__lss.playReveal()' }).catch(() => {});
          };
          showWindow(1, playReveal);
          // Если оконный менеджер не ответил, не оставляем интерфейс прозрачным.
          setTimeout(playReveal, 3000);
        }, 700);
      });
      else finishSplash();
    } });
    if (startupGate) await hideDiscordWorkspace();
  }
  const platformArgs = process.platform === 'linux' ? [
    '--enable-features=WaylandWindowDecorations,WebRTCPipeWireCapturer,PulseaudioLoopbackForCast',
  ] : [];
  // Discord начинает с невидимым окном (без minimize, которое ломает отрисовку на Wayland).
  hiddenForSplash = !!(startupGate && process.platform === 'linux' && !process.env.DISCORD_PATH &&
    (process.env.HYPRLAND_INSTANCE_SIGNATURE || process.env.DESKTOP_SESSION === 'hyprland'));
  const minimizedArgs = (startMinimized || hiddenForSplash || (startupGate && process.platform === 'win32')) ? ['--start-minimized'] : [];

  if (!portMode) {
    log('запуск ' + exe + ' (режим pipe)');
    const child = spawn(exe, ['--remote-debugging-pipe', ...minimizedArgs, ...platformArgs, ...extraArgs], { cwd, stdio: ['ignore', 'ignore', 'ignore', 'pipe', 'pipe'] });
    discordChild = child;
    discordPid = child.pid;
    if (await runPipe(child)) return;
    if (quitRequested) return;
    // Pipe не сработал: завершаем свой же запущенный экземпляр и пробуем через порт.
    killOwnChild(child);
    log('переход на режим порта (127.0.0.1:' + port + ')');
    await new Promise((r) => setTimeout(r, 2500));
  }

  log('запуск ' + exe + ` (режим порта ${port})`);
  const portChild = spawn(exe, ['--remote-debugging-port=' + port, ...minimizedArgs, ...platformArgs, ...extraArgs], { cwd, detached: true, stdio: 'ignore' });
  discordChild = portChild;
  discordPid = portChild.pid;
  portChild.unref();
  await runPort();
}

// Раз в минуту записываем в лог, сколько запросов телеметрии остановлено (если число растёт).
let lastReported = 0;
setInterval(() => {
  const total = telemetry.stats() + stubbedInPage;
  if (total > lastReported) {
    log(`[telemetry] остановлено: заглушкой ${stubbedInPage}, сетью ${telemetry.stats()}`);
    lastReported = total;
  }
}, 60000).unref();

main().then(() => { if (startupGate) startupGate.cancel(); if (splash) splash.finish(); process.exit(process.exitCode || 0); }).catch((err) => {
  if (startupGate) startupGate.cancel();
  if (splash) splash.finish();
  notify('Ошибка лаунчера: ' + err.message);
  process.exit(1);
});
