// Preload-скрипт. Работает в изолированном мире: DOM страницы общий, а JS-переменные
// страницы нам не видны (и наши ей тоже). Ничего не пробрасываем в страницу через
// contextBridge — токены и данные Discord этому коду не нужны и не читаются.
//
// ВАЖНО: в режиме sandbox preload не может подключать свои файлы через require
// (доступен только 'electron'), поэтому весь код лежит в одном файле.
const { ipcRenderer } = require('electron');

// ---------- Применение настроек ----------

// Подбор цвета текста на акценте: яркий акцент → тёмный текст, тёмный → белый.
function readableTextOn(hex) {
  const n = parseInt(hex.slice(1), 16);
  const [r, g, b] = [(n >> 16) & 255, (n >> 8) & 255, n & 255];
  const luminance = (0.299 * r + 0.587 * g + 0.114 * b) / 255;
  return luminance > 0.55 ? '#06110b' : '#ffffff';
}

// Настройки превращаются в CSS в отдельной таблице стилей документа (adoptedStyleSheets).
// Inline-стиль на <html> не годится: Discord при загрузке сам перезаписывает атрибут style.
// Все значения идут с !important: после входа Discord догружает ещё стили с темами, и без
// !important при равной специфичности побеждали бы они (так цвета фона и «не менялись»).
const varsSheet = new CSSStyleSheet();
let varsSheetAttached = false;
let wallpaperData = null; // data:-URL картинки фона (или null)

// Слои фона (CSS-градиенты). 'chat' — чат и список участников, 'side' — серверы и панель пользователя.
// Размер и позиция слоя пишутся прямо в слой («0 0 / 32px 32px»), потому что мы кладём слои
// в «крючки» Discord --background-gradient-*, где отдельного background-size у нас нет.
const ACC = (p) => `color-mix(in srgb, var(--lss-accent) ${p}%, transparent)`;
const BG_STYLES = {
  flat: { chat: '', side: '' },
  glow: {
    chat: `radial-gradient(85% 55% at 100% 0%, ${ACC(13)}, transparent 70%)`,
    side: `linear-gradient(180deg, ${ACC(10)}, transparent 45%)`,
  },
  aurora: {
    chat: `radial-gradient(70% 50% at 0% 0%, ${ACC(14)}, transparent 70%), `
      + `radial-gradient(65% 55% at 100% 100%, color-mix(in srgb, color-mix(in srgb, var(--lss-accent) 50%, #7c3aed) 16%, transparent), transparent 70%)`,
    side: `linear-gradient(200deg, ${ACC(14)}, transparent 40%), linear-gradient(20deg, ${ACC(8)}, transparent 35%)`,
  },
  grid: {
    chat: `linear-gradient(${ACC(5)} 1px, transparent 1px) 0 0 / 32px 32px, linear-gradient(90deg, ${ACC(5)} 1px, transparent 1px) 0 0 / 32px 32px`,
    side: `linear-gradient(180deg, ${ACC(8)}, transparent 30%)`,
  },
};

// Системные шрифты (внешние не грузим — это лишний трафик и память).
const FONTS = {
  discord: null, // штатный шрифт Discord
  segoe: "'Segoe UI', system-ui, sans-serif",
  trebuchet: "'Trebuchet MS', sans-serif",
  georgia: 'Georgia, serif',
  consolas: "Consolas, 'Cascadia Mono', monospace",
};

function applySettings(s) {
  const bg = BG_STYLES[s.bgStyle] || BG_STYLES.flat;
  const font = FONTS[s.font];
  const wp = s.wallpaper && wallpaperData;

  // Цвет панели: обычный фон Discord или (при обоях) он же, но полупрозрачный.
  const pane = (name) => (wp
    ? `color-mix(in srgb, var(--background-base-${name}) ${s.panelAlpha}%, transparent)`
    : `var(--background-base-${name})`);

  // «Крючки» Discord: именно их читают внутренние блоки чата (content_), списка участников,
  // списка серверов и панели пользователя: background: var(--background-gradient-X, запасной цвет).
  // Кладём слои градиента + цвет панели последним слоем. Для плоского стиля без обоев не трогаем.
  const hooks = (bg.chat || bg.side || wp) ? `
    --background-gradient-chat: ${bg.chat ? bg.chat + ', ' : ''}${pane('lower')} !important;
    --background-gradient-high: ${bg.side ? bg.side + ', ' : ''}${pane('lowest')} !important;
    --background-gradient-highest: ${bg.side ? bg.side + ', ' : ''}${pane('low')} !important;` : '';

  // Картинка на фон окна + прозрачность внешних контейнеров, чтобы её было видно сквозь панели.
  const wallpaperCss = wp ? `
    html { background: #000 url("${wallpaperData}") center / cover no-repeat fixed !important; }
    body, [class*="appMount_"], [class*="app_"], [class*="appAsidePanelWrapper_"], [class*="notAppAsidePanel_"] {
      background: transparent !important;
    }
    :root:root { --app-frame-background: transparent !important; }` : '';

  // Колонка каналов берёт фон напрямую (background: var(--background-base-lowest)), без «крючка».
  const sidebarCss = `
    [class*="sidebar_"] {
      ${bg.side ? `background-image: ${bg.side} !important;` : ''}
      ${wp ? `background-color: ${pane('lowest')} !important;` : ''}
    }`;

  varsSheet.replaceSync(`
    :root:root, .theme-dark.theme-dark, .theme-darker.theme-darker, .theme-light.theme-light {
      --lss-accent: ${s.accent} !important;
      --lss-on-accent: ${readableTextOn(s.accent)} !important;
      --lss-radius: ${s.radius}px !important;
      --lss-blur: ${s.blur}px !important;
      --lss-glow: ${s.glow ? 1 : 0} !important;
      --lss-tint: ${s.tint} !important;
      ${font ? `--font-primary: ${font} !important;` : ''}${hooks}
    }${wallpaperCss}${sidebarCss}`);
  if (!varsSheetAttached) {
    document.adoptedStyleSheets = [...document.adoptedStyleSheets, varsSheet];
    varsSheetAttached = true;
  }
  if (host) host.dataset.corner = s.corner;
}

// ---------- Панель настроек ----------

const PRESETS = ['#00e08a', '#22d3ee', '#a78bfa', '#f472b6', '#fb923c', '#f87171', '#facc15', '#e5e7eb'];
const CORNERS = [['tl', 'Верх слева'], ['tr', 'Верх справа'], ['bl', 'Низ слева'], ['br', 'Низ справа']];
const BG_OPTIONS = [['flat', 'Плоский'], ['glow', 'Свечение'], ['aurora', 'Аврора'], ['grid', 'Сетка']];
const FONT_OPTIONS = [['discord', 'Как в Discord'], ['segoe', 'Segoe UI'], ['trebuchet', 'Trebuchet MS'], ['georgia', 'Georgia (с засечками)'], ['consolas', 'Consolas (моно)']];

let settings = null;
let host = null;
let panel = null;
const controls = {}; // ключ настройки -> функция обновления элемента управления

// Стили панели. adoptedStyleSheets вместо <style>: не зависит от CSP страницы.
const PANEL_CSS = `
  :host { all: initial; position: fixed; z-index: 2147483647; font: 13px/1.4 system-ui, 'Segoe UI', sans-serif; color: #e8f5ee; }
  :host([data-corner="br"]) { right: 16px; bottom: 16px; }
  :host([data-corner="bl"]) { left: 16px; bottom: 16px; }
  :host([data-corner="tr"]) { right: 16px; top: 16px; }
  :host([data-corner="tl"]) { left: 16px; top: 16px; }
  * { box-sizing: border-box; font-family: 'Segoe UI', system-ui, -apple-system, sans-serif; }
  input[type=checkbox] { accent-color: var(--a); width: 16px; height: 16px; }
  .fab { width: 38px; height: 38px; border-radius: 50%; border: 1px solid color-mix(in srgb, var(--a) 40%, transparent);
    background: rgba(8,8,8,.85); color: var(--a); font-size: 19px; cursor: pointer; opacity: .55;
    transition: opacity .15s, box-shadow .15s, transform .15s; display: grid; place-items: center; }
  .fab:hover, .fab.open { opacity: 1; box-shadow: 0 0 18px color-mix(in srgb, var(--a) 45%, transparent); }
  .fab.open { transform: rotate(60deg); }
  .panel { position: absolute; width: 270px; padding: 14px; border-radius: 14px;
    background: rgba(8,8,8,.92); backdrop-filter: blur(16px); border: 1px solid color-mix(in srgb, var(--a) 28%, transparent);
    box-shadow: 0 16px 48px rgba(0,0,0,.65); display: none; max-height: calc(100vh - 80px); overflow-y: auto; }
  .panel.open { display: block; }
  :host([data-corner="br"]) .panel { right: 0; bottom: 48px; }
  :host([data-corner="bl"]) .panel { left: 0; bottom: 48px; }
  :host([data-corner="tr"]) .panel { right: 0; top: 48px; }
  :host([data-corner="tl"]) .panel { left: 0; top: 48px; }
  h3 { margin: 0 0 10px; font-size: 14px; color: var(--a); letter-spacing: .02em; }
  .row { margin-bottom: 12px; }
  .row > label, .row > .lbl { display: flex; justify-content: space-between; margin-bottom: 5px; color: #9bb5a7; font-size: 12px; }
  .swatches { display: flex; gap: 6px; flex-wrap: wrap; align-items: center; }
  .sw { width: 22px; height: 22px; border-radius: 50%; border: 2px solid transparent; cursor: pointer; padding: 0; }
  .sw.on { border-color: #fff; }
  input[type=color] { width: 26px; height: 22px; padding: 0; border: 1px solid #333; border-radius: 6px; background: none; cursor: pointer; }
  input[type=range] { width: 100%; accent-color: var(--a); }
  select { width: 100%; background: #111; color: #e8f5ee; border: 1px solid #2a2a2a; border-radius: 8px; padding: 5px 7px; }
  .toggle { display: flex; justify-content: space-between; align-items: center; color: #9bb5a7; font-size: 12px; }
  .btns { display: flex; gap: 6px; }
  button.btn { flex: 1; padding: 6px; border-radius: 8px; border: 1px solid #2a2a2a; background: #111; color: #cfe5d9; cursor: pointer; font-size: 12px; }
  button.btn:hover { border-color: var(--a); color: #fff; }
  button.reset { width: 100%; margin-top: 2px; padding: 7px; border-radius: 8px; border: 1px solid #2a2a2a; background: #111; color: #9bb5a7; cursor: pointer; }
  button.reset:hover { color: #fff; border-color: var(--a); }
`;

// Мини-хелпер создания элементов (без innerHTML — не зависим от Trusted Types).
function el(tag, props = {}, ...children) {
  const node = document.createElement(tag);
  for (const [k, v] of Object.entries(props)) {
    if (k === 'class') node.className = v;
    else if (k === 'text') node.textContent = v;
    else if (k.startsWith('on')) node.addEventListener(k.slice(2), v);
    else node.setAttribute(k, v);
  }
  node.append(...children);
  return node;
}

// Изменение одной настройки: применяем сразу, сохраняем через main (там проверка значений).
function setSetting(key, value) {
  settings = { ...settings, [key]: value };
  applySettings(settings);
  ipcRenderer.send('lss:settings:set', { [key]: value });
  // --a (цвет акцента для самой панели) наследуется внутрь shadow DOM от хоста.
  host.style.setProperty('--a', settings.accent);
}

function sliderRow(key, label, min, max, unit) {
  const value = el('span', { text: settings[key] + unit });
  const input = el('input', { type: 'range', min, max, step: 1, value: settings[key] });
  input.addEventListener('input', () => {
    value.textContent = input.value + unit;
    setSetting(key, Number(input.value));
  });
  controls[key] = () => { input.value = settings[key]; value.textContent = settings[key] + unit; };
  return el('div', { class: 'row' }, el('label', {}, el('span', { text: label }), value), input);
}

function accentRow() {
  const wrap = el('div', { class: 'swatches' });
  const picker = el('input', { type: 'color', value: settings.accent, title: 'Свой цвет' });
  const swatches = PRESETS.map((c) => {
    const b = el('button', { class: 'sw', title: c, style: `background:${c}` });
    b.addEventListener('click', () => setSetting('accent', c));
    return b;
  });
  picker.addEventListener('input', () => setSetting('accent', picker.value));
  wrap.append(...swatches, picker);
  controls.accent = () => {
    picker.value = settings.accent;
    swatches.forEach((b, i) => b.classList.toggle('on', PRESETS[i].toLowerCase() === settings.accent.toLowerCase()));
  };
  // Подсветка текущего пресета при каждом изменении.
  const refresh = controls.accent;
  picker.addEventListener('input', refresh);
  swatches.forEach((b) => b.addEventListener('click', refresh));
  return el('div', { class: 'row' }, el('div', { class: 'lbl' }, el('span', { text: 'Акцентный цвет' })), wrap);
}

function glowRow() {
  const box = el('input', { type: 'checkbox' });
  box.checked = settings.glow;
  box.addEventListener('change', () => setSetting('glow', box.checked));
  controls.glow = () => { box.checked = settings.glow; };
  return el('div', { class: 'row toggle' }, el('span', { text: 'Свечение' }), box);
}

// Картинка на фон: диалог выбора файла открывает main-процесс, сюда приходит готовый data:-URL.
function wallpaperRow() {
  const status = el('span', { text: '' });
  const refresh = () => { status.textContent = settings.wallpaper && wallpaperData ? 'включена' : 'нет'; };
  const pick = el('button', { class: 'btn', text: 'Выбрать картинку…' });
  const clear = el('button', { class: 'btn', text: 'Убрать' });
  pick.addEventListener('click', async () => {
    const data = await ipcRenderer.invoke('lss:wallpaper:choose');
    if (!data) return;
    wallpaperData = data;
    settings = { ...settings, wallpaper: true };
    applySettings(settings);
    refresh();
  });
  clear.addEventListener('click', async () => {
    await ipcRenderer.invoke('lss:wallpaper:clear');
    wallpaperData = null;
    settings = { ...settings, wallpaper: false };
    applySettings(settings);
    refresh();
  });
  controls.wallpaper = refresh;
  refresh();
  return el('div', { class: 'row' }, el('div', { class: 'lbl' }, el('span', { text: 'Картинка на фон' }), status), el('div', { class: 'btns' }, pick, clear));
}

// Диагностика: что лежит под основными областями окна (только классы и цвета, без текста).
async function runDiagnostics(statusEl) {
  const describe = (e) => {
    const cs = getComputedStyle(e);
    const cls = (typeof e.className === 'string' ? e.className : '').split(/\s+/).filter(Boolean).slice(0, 3).join('.');
    return '  ' + e.tagName.toLowerCase() + (cls ? '.' + cls : '') + '  bg=' + cs.backgroundColor
      + '  img=' + cs.backgroundImage.slice(0, 70) + '  base-low=' + cs.getPropertyValue('--background-base-low').trim().slice(0, 60);
  };
  const w = window.innerWidth, h = window.innerHeight;
  const points = [['сервера', 36, h / 2], ['каналы', 150, h / 2], ['чат', w / 2, h * 0.45], ['участники', w - 100, h / 2]];
  const root = getComputedStyle(document.documentElement);
  const lines = [
    'html: ' + document.documentElement.className,
    'таблиц стилей: ' + document.styleSheets.length,
    'гради-крючок chat: ' + root.getPropertyValue('--background-gradient-chat').trim().slice(0, 120),
    'base-low на html: ' + root.getPropertyValue('--background-base-low').trim(),
    'app-frame-background: ' + root.getPropertyValue('--app-frame-background').trim(),
    '',
  ];
  for (const [name, x, y] of points) {
    lines.push('== ' + name + ' (' + Math.round(x) + ',' + Math.round(y) + ')');
    document.elementsFromPoint(x, y).filter((e) => e !== host).slice(0, 14).forEach((e) => lines.push(describe(e)));
  }
  const file = await ipcRenderer.invoke('lss:diag:save', lines.join('\n'));
  statusEl.textContent = file ? 'отчёт сохранён' : 'не удалось';
}

// Универсальный выпадающий список: options — массив пар [значение, подпись].
function selectRow(key, label, options) {
  const select = el('select', {}, ...options.map(([v, t]) => el('option', { value: v, text: t })));
  select.value = settings[key];
  select.addEventListener('change', () => setSetting(key, select.value));
  controls[key] = () => { select.value = settings[key]; };
  return el('div', { class: 'row' }, el('div', { class: 'lbl' }, el('span', { text: label })), select);
}

function buildUI() {
  host = el('div', { id: 'lss-ds-root', 'data-corner': settings.corner });
  // mode: 'closed' — страница не может залезть в наш shadow DOM и подсмотреть/подменить элементы.
  const shadow = host.attachShadow({ mode: 'closed' });
  const sheet = new CSSStyleSheet();
  sheet.replaceSync(PANEL_CSS);
  shadow.adoptedStyleSheets = [sheet];

  const fab = el('button', { class: 'fab', title: 'Настройки интерфейса', text: '⚙' });
  const resetBtn = el('button', { class: 'reset', text: 'Сбросить по умолчанию' });
  const diagStatus = el('span', { text: '', style: 'margin-left:8px;color:#9bb5a7;font-size:12px' });
  const diagBtn = el('button', { class: 'btn', text: 'Диагностика интерфейса', style: 'width:auto;padding:6px 10px;flex:none' });
  diagBtn.addEventListener('click', () => runDiagnostics(diagStatus));
  panel = el('div', { class: 'panel' },
    el('h3', { text: 'Настройки интерфейса' }),
    accentRow(),
    selectRow('bgStyle', 'Стиль фона', BG_OPTIONS),
    sliderRow('tint', 'Оттенок в фонах', 0, 16, ''),
    sliderRow('radius', 'Скругление', 0, 24, 'px'),
    sliderRow('blur', 'Размытие «стекла» (вход)', 0, 30, 'px'),
    glowRow(),
    wallpaperRow(),
    sliderRow('panelAlpha', 'Непрозрачность панелей (с картинкой)', 20, 100, '%'),
    selectRow('font', 'Шрифт', FONT_OPTIONS),
    selectRow('corner', 'Положение кнопки', CORNERS),
    el('div', { class: 'row' }, diagBtn, diagStatus),
    resetBtn,
  );

  const toggle = (open) => {
    panel.classList.toggle('open', open);
    fab.classList.toggle('open', open);
  };
  fab.addEventListener('click', (e) => { e.stopPropagation(); toggle(!panel.classList.contains('open')); });
  panel.addEventListener('click', (e) => e.stopPropagation());
  // Клик вне панели и Esc закрывают её.
  document.addEventListener('click', () => toggle(false));
  document.addEventListener('keydown', (e) => { if (e.key === 'Escape') toggle(false); });

  resetBtn.addEventListener('click', async () => {
    const defaults = await ipcRenderer.invoke('lss:settings:reset');
    if (!defaults) return;
    settings = defaults;
    wallpaperData = null;
    applySettings(settings);
    host.style.setProperty('--a', settings.accent);
    Object.values(controls).forEach((update) => update());
  });

  shadow.append(fab, panel);
  host.style.setProperty('--a', settings.accent);
  controls.accent();
  document.documentElement.appendChild(host);
}

// ---------- Запуск ----------

// Preload стартует раньше, чем у страницы появляется <html>, поэтому ждём корневой элемент.
function whenRootReady() {
  if (document.documentElement) return Promise.resolve();
  return new Promise((resolve) => {
    const obs = new MutationObserver(() => {
      if (document.documentElement) { obs.disconnect(); resolve(); }
    });
    obs.observe(document, { childList: true });
  });
}

async function init() {
  const [loaded] = await Promise.all([ipcRenderer.invoke('lss:settings:get'), whenRootReady()]);
  if (!loaded) return; // страница не из разрешённого списка — ничего не делаем
  settings = loaded;
  if (settings.wallpaper) wallpaperData = await ipcRenderer.invoke('lss:wallpaper:get');
  applySettings(settings); // переменные ставим сразу, чтобы не мигала тема по умолчанию
  const mount = () => buildUI();
  if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', mount, { once: true });
  else mount();
}

init();

// Этап 4 (загрузчик патчей) будет здесь: через webFrame.executeJavaScript
// код попадает в основной мир страницы ДО скриптов Discord.
