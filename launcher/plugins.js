// Менеджер плагинов (сторона лаунчера): находит плагины в папке plugins/, проверяет манифесты,
// хранит «включено» и настройки. Сам код плагина исполняется в странице Discord (inject/plugins.js).
//
// Модель безопасности (важно понимать):
//   * Плагин — это обычный JavaScript, который работает ВНУТРИ страницы Discord, а значит, технически
//     имеет тот же доступ, что и сама страница (в том числе к токену аккаунта). Песочницы нет и
//     быть не может, поэтому правило одно: ставьте только плагины, которые написали сами или прочитали
//     целиком. Никаких загрузок из интернета, никаких «магазинов плагинов» в проекте нет.
//   * Включение привязано к хешу файлов. Если файлы плагина изменились после того, как вы его включили
//     (подмена, правка), он НЕ запустится сам: в панели появится «Файлы изменены» и кнопка
//     «Перезагрузить», которая запоминает новую версию. Это защита от тихой подмены кода.
//   * Страница (недоверенная сторона) присылает только id, включено/выключено и значения настроек;
//     код плагина всегда читается лаунчером с диска, страница его подменить не может.
const fs = require('fs');
const path = require('path');
const crypto = require('crypto');

const ID_RE = /^[a-z0-9][a-z0-9-]{1,31}$/;
const KEY_RE = /^[A-Za-z0-9_]{1,30}$/;
const MAX_CODE = 300_000;       // размер index.js
const MAX_CSS = 200_000;        // размер style.css
const MAX_STORAGE = 64_000;     // всего на один плагин (JSON)
const MAX_PLUGINS = 50;
const SETTING_TYPES = new Set(['toggle', 'select', 'number', 'text']);

const str = (v, max) => (typeof v === 'string' ? v.slice(0, max) : '');

// Проверка описания одной настройки из plugin.json. Возвращает очищенный объект или null.
function cleanSetting(s) {
  if (!s || typeof s !== 'object' || !KEY_RE.test(s.key) || !SETTING_TYPES.has(s.type)) return null;
  const out = { key: s.key, type: s.type, label: str(s.label, 60) || s.key, hint: str(s.hint, 150) };
  if (s.type === 'toggle') out.default = s.default === true;
  if (s.type === 'text') { out.maxLength = Math.min(Number(s.maxLength) || 100, 500); out.default = str(s.default, out.maxLength); }
  if (s.type === 'number') {
    out.min = Number.isFinite(s.min) ? s.min : 0;
    out.max = Number.isFinite(s.max) ? s.max : 100;
    out.step = Number.isFinite(s.step) && s.step > 0 ? s.step : 1;
    out.default = Math.min(out.max, Math.max(out.min, Number.isFinite(s.default) ? s.default : out.min));
  }
  if (s.type === 'select') {
    out.options = (Array.isArray(s.options) ? s.options : []).slice(0, 20)
      .filter((o) => Array.isArray(o) && typeof o[0] === 'string').map((o) => [o[0].slice(0, 40), str(o[1], 60) || o[0]]);
    if (!out.options.length) return null;
    out.default = out.options.some((o) => o[0] === s.default) ? s.default : out.options[0][0];
  }
  return out;
}

// Значение настройки приводится к допустимому для её типа (или undefined, если не годится).
function cleanValue(def, v) {
  if (def.type === 'toggle') return typeof v === 'boolean' ? v : undefined;
  if (def.type === 'text') return typeof v === 'string' ? v.slice(0, def.maxLength) : undefined;
  if (def.type === 'number') return Number.isFinite(v) ? Math.min(def.max, Math.max(def.min, v)) : undefined;
  if (def.type === 'select') return def.options.some((o) => o[0] === v) ? v : undefined;
  return undefined;
}

function createManager({ dir, stateFile, log }) {
  let state = { enabled: {}, storage: {} };       // enabled[id] = хеш файлов на момент включения
  try {
    const raw = JSON.parse(fs.readFileSync(stateFile, 'utf8'));
    if (raw && typeof raw === 'object') state = { enabled: raw.enabled || {}, storage: raw.storage || {} };
  } catch { /* файла ещё нет */ }

  let saveTimer = null;
  const save = () => {
    clearTimeout(saveTimer);
    saveTimer = setTimeout(() => fs.writeFile(stateFile, JSON.stringify(state, null, 2), () => {}), 300);
  };

  let found = new Map();                         // id -> {manifest, code, css, hash} или {error}

  // Сканирование папки: каждая вложенная папка с plugin.json — кандидат.
  function scan() {
    found = new Map();
    let names = [];
    try { names = fs.readdirSync(dir, { withFileTypes: true }).filter((d) => d.isDirectory()).map((d) => d.name); } catch { /* папки нет */ }
    for (const name of names.slice(0, MAX_PLUGINS)) {
      try {
        const base = path.join(dir, name);
        const m = JSON.parse(fs.readFileSync(path.join(base, 'plugin.json'), 'utf8'));
        if (m.id !== name || !ID_RE.test(m.id)) throw new Error('id в plugin.json должен совпадать с именем папки (a-z, 0-9, дефис)');
        const read = (file, max) => {
          try {
            const st = fs.statSync(path.join(base, file));
            if (st.size > max) throw new Error(file + ' больше ' + max + ' байт');
            return fs.readFileSync(path.join(base, file), 'utf8');
          } catch (e) { if (e.code === 'ENOENT') return ''; throw e; }
        };
        const code = read('index.js', MAX_CODE);
        const css = read('style.css', MAX_CSS);
        if (!code && !css) throw new Error('нет ни index.js, ни style.css');
        const manifest = {
          id: m.id, name: str(m.name, 40) || m.id, version: str(m.version, 16) || '0.0.0',
          description: str(m.description, 200), author: str(m.author, 40),
          settings: (Array.isArray(m.settings) ? m.settings : []).slice(0, 20).map(cleanSetting).filter(Boolean),
        };
        const hash = crypto.createHash('sha256').update(JSON.stringify(m)).update('\0').update(code).update('\0').update(css).digest('hex');
        found.set(m.id, { manifest, code, css, hash });
      } catch (e) {
        found.set(name, { error: String(e.message || e).slice(0, 200), manifest: { id: name, name, version: '', description: '', author: '', settings: [] } });
      }
    }
    return found;
  }
  scan();

  // Значения настроек с учётом умолчаний из манифеста.
  function valuesOf(id) {
    const p = found.get(id);
    const out = {};
    for (const def of (p && p.manifest.settings) || []) out[def.key] = def.default;
    const saved = state.storage[id] || {};
    for (const [k, v] of Object.entries(saved)) {
      const def = p && p.manifest.settings.find((d) => d.key === k);
      if (!def) { out[k] = v; continue; }
      const c = cleanValue(def, v);
      if (c !== undefined) out[k] = c;
    }
    return out;
  }

  // Статус для панели: off (выключен), on (включён, файлы те же), changed (файлы изменились), invalid (ошибка).
  function statusOf(id) {
    const p = found.get(id);
    if (!p || p.error) return 'invalid';
    if (!state.enabled[id]) return 'off';
    return state.enabled[id] === p.hash ? 'on' : 'changed';
  }

  function list() {
    return [...found.entries()].map(([id, p]) => ({
      ...p.manifest, status: statusOf(id), error: p.error || '', values: p.error ? {} : valuesOf(id),
    }));
  }

  // Что отправить странице для запуска: только включённые и неизменённые.
  function startInfo(id) {
    const p = found.get(id);
    if (!p || p.error || statusOf(id) !== 'on') return null;
    return { info: { id, manifest: p.manifest, css: p.css, values: valuesOf(id) }, code: p.code };
  }

  function setEnabled(id, on) {
    const p = found.get(id);
    if (!p || p.error) return false;
    if (on) state.enabled[id] = p.hash; else delete state.enabled[id];
    save();
    return true;
  }

  // Запомнить новые файлы как одобренные (кнопка «Перезагрузить»).
  const approve = (id) => setEnabled(id, true);

  function setValue(id, key, value) {
    const p = found.get(id);
    if (!p || p.error || !KEY_RE.test(String(key))) return false;
    const def = p.manifest.settings.find((d) => d.key === key);
    let v = value;
    if (def) {
      v = cleanValue(def, value);
      if (v === undefined) return false;
    } else if (JSON.stringify(value) === undefined) return false;
    const next = { ...(state.storage[id] || {}), [key]: v };
    if (JSON.stringify(next).length > MAX_STORAGE) return false;
    state.storage[id] = next;
    save();
    return true;
  }

  return { scan, list, startInfo, setEnabled, approve, setValue, statusOf, ids: () => [...found.keys()], log };
}

module.exports = { createManager };
