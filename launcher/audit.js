// Режим аудита (npm run discord:audit): собирает сводку сетевой активности Discord, чтобы видеть,
// что уходит наружу и какая телеметрия остаётся незаблокированной. Два уровня проверки:
//   1. Запросы ОКНА Discord (через CDP, домен Network): хосты, нормализованные пути, статусы.
//   2. Сетевые соединения ПРОЦЕССОВ Discord (в том числе главного, который окно не видит):
//      удалённые адреса по таблице TCP Windows, с пометкой «сеть Cloudflare (серверы Discord)» или «вне».
// Только наблюдение: запросы не меняются, тела и заголовки (токены!) не читаются и не сохраняются.
// Имена файлов вложений и ID в адресах заменяются (:file, :id), чтобы отчёт не раскрывал переписку.
const fs = require('fs');
const path = require('path');
const { execFile } = require('child_process');

// Свои домены Discord: их запросы нужны для работы, но могут содержать аналитику (см. подозрительные слова).
const FIRST_PARTY = /(^|\.)(discord\.com|discordapp\.com|discordapp\.net|discord\.gg|discord\.media|discordcdn\.com|discord\.new|discord\.gift|discord\.gifts|discordstatus\.com)$/;
// Слова в адресе, по которым запрос похож на аналитику или трекинг (collectibles — это магазин, не трекинг).
const SUSPICIOUS = /science|track|metric|analytic|telemetry|sentry|datadog|segment|amplitude|mixpanel|braze|appsflyer|adjust|doubleclick|googletagmanager|facebook|tiktok|snapchat|hotjar|fullstory|newrelic|bugsnag|crashlytics|beacon|collect(?!ibles)|pixel/i;

function normalize(rawUrl) {
  try {
    const u = new URL(rawUrl);
    // Не сеть: sentry-ipc:// (канал Sentry между окном и главным процессом), chrome-extension:// и т.п.
    if (!/^https?:$/.test(u.protocol)) return { host: `(локальный протокол ${u.protocol}//${u.hostname})`, path: u.pathname.replace(/\/[\w-]{20,}/g, '/:key'), local: true };
    const p = u.pathname
      .replace(/\/attachments\/\d+\/\d+\/[^/]+/, '/attachments/:id/:id/:file') // имена файлов из чатов не сохраняем
      .replace(/\d{15,}/g, ':id').replace(/[0-9a-f]{32,}/gi, ':hash').replace(/\/[\w-]{40,}/g, '/:token');
    return { host: u.hostname, path: p, local: false };
  } catch {
    return { host: 'invalid-url', path: '', local: false };
  }
}

// ---------- Соединения процессов (Windows) ----------

// Диапазоны сети Cloudflare, где работают серверы Discord (gateway, API, CDN).
const CLOUDFLARE = ['173.245.48.0/20', '103.21.244.0/22', '103.22.200.0/22', '103.31.4.0/22', '141.101.64.0/18', '108.162.192.0/18',
  '190.93.240.0/20', '188.114.96.0/20', '197.234.240.0/22', '198.41.128.0/17', '162.158.0.0/15', '104.16.0.0/13', '104.24.0.0/14',
  '172.64.0.0/13', '131.0.72.0/22', '162.159.0.0/16'];
const ipToInt = (ip) => ip.split('.').reduce((a, b) => (a * 256) + Number(b), 0);
const inCidr = (ip, cidr) => {
  const [base, bits] = cidr.split('/');
  const size = 2 ** (32 - Number(bits));
  const start = ipToInt(base);
  const n = ipToInt(ip);
  return n >= start && n < start + size;
};
const isCloudflare = (ip) => /^\d+\.\d+\.\d+\.\d+$/.test(ip) && CLOUDFLARE.some((c) => inCidr(ip, c));

// PowerShell: «роль|адрес|порт» для каждого внешнего TCP-соединения процессов с этим именем.
const PS_SNAPSHOT = [
  '$n = $env:LSS_PN;',
  '$roles = @{}; Get-CimInstance Win32_Process -Filter "Name=\'$n.exe\'" | ForEach-Object {',
  '  $t = \'main\'; if ($_.CommandLine -match \'--type=([\\w-]+)\') { $t = $Matches[1] }',
  '  if ($_.CommandLine -match \'utility-sub-type=([\\w\\.]+)\') { $t += \'/\' + $Matches[1] }',
  '  $roles[[int]$_.ProcessId] = $t };',
  '$ids = @($roles.Keys);',
  'Get-NetTCPConnection -State Established -ErrorAction SilentlyContinue | Where-Object { $ids -contains $_.OwningProcess -and $_.RemoteAddress -notmatch \'^(127\\.|::1|0\\.0\\.0\\.0)\' } |',
  '  ForEach-Object { "$($roles[[int]$_.OwningProcess])|$($_.RemoteAddress)|$($_.RemotePort)" }',
].join(' ');

function install(session, log, dataDir, getCounters) {
  const requests = new Map(); // requestId -> ключ (чтобы связать ответ с запросом)
  const table = new Map();    // "МЕТОД хост путь" -> { count, statuses: Map }
  const MAX_KEYS = 3000;
  const sockets = new Map();  // "роль адрес:порт" -> сколько снимков видели соединение
  let snapshots = 0;

  const keyFor = (method, url) => {
    const n = normalize(url);
    return { key: `${method} ${n.host}${n.path}`, host: n.host, path: n.path, method, local: n.local };
  };

  session.send('Network.enable').catch(() => {});
  session.on('Network.requestWillBeSent', ({ requestId, request }) => {
    // blob: и data: это внутренние адреса страницы (в том числе наши подмены заглушки), не сеть.
    if (/^(blob|data):/.test(request.url)) return;
    const k = keyFor(request.method, request.url);
    requests.set(requestId, k.key);
    if (requests.size > 5000) requests.delete(requests.keys().next().value);
    if (!table.has(k.key) && table.size >= MAX_KEYS) return;
    const row = table.get(k.key) || { host: k.host, path: k.path, method: k.method, local: k.local, count: 0, statuses: new Map() };
    row.count += 1;
    table.set(k.key, row);
  });
  const mark = (requestId, label) => {
    const row = table.get(requests.get(requestId));
    if (row) row.statuses.set(label, (row.statuses.get(label) || 0) + 1);
  };
  session.on('Network.responseReceived', ({ requestId, response }) => mark(requestId, String(response.status)));
  session.on('Network.loadingFailed', ({ requestId, errorText }) => mark(requestId, errorText.includes('BLOCKED') ? 'заблокирован нами' : errorText));

  // Снимок соединений процессов раз в 30 секунд (Windows и Linux).
  const takeSnapshot = () => {
    if (process.platform === 'win32') {
      execFile('powershell', ['-NoProfile', '-Command', PS_SNAPSHOT],
        { env: { ...process.env, LSS_PN: process.env.LSS_PROC_NAME || 'Discord' }, windowsHide: true, timeout: 20000 },
        (err, stdout) => {
          if (err) return;
          snapshots += 1;
          for (const line of stdout.split(/\r?\n/).filter(Boolean)) {
            const [role, ip, port] = line.split('|');
            const key = `${role}|${ip}:${port}`;
            sockets.set(key, (sockets.get(key) || 0) + 1);
          }
        });
    } else if (process.platform === 'linux') {
      const targetProc = (process.env.LSS_PROC_NAME || 'discord').toLowerCase();
      execFile('ss', ['-t', '-p', '-H', 'state', 'established'], { timeout: 20000 }, (err, stdout) => {
        if (err) return;
        snapshots += 1;
        for (const line of stdout.split('\n')) {
          const m = line.match(/\s+([0-9a-fA-F.:]+):(\w+)\s+users:\(\("([^"]+)",pid=(\d+)/);
          if (!m) continue;
          const [, remoteIp, remotePort, procName, pid] = m;
          if (!procName.toLowerCase().includes(targetProc)) continue;
          if (/^(127\.|::1|0\.0\.0\.0)/.test(remoteIp)) continue;

          let role = 'main';
          try {
            const cmd = fs.readFileSync('/proc/' + pid + '/cmdline', 'utf8');
            const t = cmd.match(/--type=([\w-]+)/);
            if (t) role = t[1];
            const u = cmd.match(/utility-sub-type=([\w.]+)/);
            if (u) role += '/' + u[1];
          } catch { /* skip */ }

          const port = remotePort === 'https' ? '443' : (remotePort === 'http' ? '80' : remotePort);
          const key = `${role}|${remoteIp}:${port}`;
          sockets.set(key, (sockets.get(key) || 0) + 1);
        }
      });
    }
  };
  takeSnapshot();
  setInterval(takeSnapshot, 30000).unref();

  const file = path.join(dataDir, 'audit.txt');
  const render = () => {
    const rows = [...table.values()];
    const fmt = (r) => `${String(r.count).padStart(5)}  ${r.method} ${r.host}${r.path}  [${[...r.statuses.entries()].map(([s, n]) => `${s}×${n}`).join(', ') || '—'}]`;
    const local = rows.filter((r) => r.local);
    const foreign = rows.filter((r) => !r.local && !FIRST_PARTY.test(r.host));
    const own = rows.filter((r) => !r.local && FIRST_PARTY.test(r.host));
    const suspicious = own.filter((r) => SUSPICIOUS.test(r.host + r.path));
    const c = getCounters();
    const outside = [...sockets.entries()].filter(([k]) => !isCloudflare(k.split('|')[1].replace(/:\d+$/, '')));
    const lines = [
      'АУДИТ ТЕЛЕМЕТРИИ (хосты и пути, без тел запросов, токенов и имён файлов)',
      `Заглушено внутри страницы: ${c.stubbed}   Заблокировано на уровне сети: ${c.blocked}`,
      '',
      '== 1. Запросы окна. Сторонние домены (не Discord). Здесь не должно быть аналитики:',
      ...(foreign.length ? foreign.sort((a, b) => b.count - a.count).slice(0, 60).map(fmt) : ['   (нет)']),
      '',
      '== 1а. Локальные протоколы (внутри компьютера, в сеть не уходят; sentry-ipc = Sentry между окном и главным процессом):',
      ...(local.length ? local.sort((a, b) => b.count - a.count).slice(0, 20).map(fmt) : ['   (нет)']),
      '',
      '== 1б. Запросы к Discord, похожие на аналитику (по словам в адресе):',
      ...(suspicious.length ? suspicious.sort((a, b) => b.count - a.count).slice(0, 40).map(fmt) : ['   (нет)']),
      '',
      `== 2. Соединения ПРОЦЕССОВ Discord (снимков: ${snapshots}). Адреса вне сети Cloudflare (серверы Discord) надо проверить:`,
      ...(snapshots === 0 ? ['   (снимков ещё нет)'] : outside.length
        ? outside.sort((a, b) => b[1] - a[1]).map(([k, n]) => `${String(n).padStart(5)}  ${k.replace('|', '  →  ')}   [ВНЕ Cloudflare]`)
        : ['   все соединения в сети Cloudflare (где находятся серверы Discord)']),
      ...(snapshots > 0 ? ['', '   Все соединения (роль процесса → адрес:порт):',
        ...[...sockets.entries()].sort((a, b) => b[1] - a[1]).slice(0, 40).map(([k, n]) => `${String(n).padStart(5)}  ${k.replace('|', '  →  ')}`)] : []),
      '',
      '== 3. Остальные запросы окна к Discord (самые частые):',
      ...own.filter((r) => !SUSPICIOUS.test(r.host + r.path)).sort((a, b) => b.count - a.count).slice(0, 50).map(fmt),
    ];
    fs.writeFile(file, lines.join('\n') + '\n', () => {});
  };
  setInterval(render, 20000).unref();
  log('аудит включён, отчёт: ' + file);
}

module.exports = { install };
