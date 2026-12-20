// Рантайм плагинов внутри страницы Discord. Код плагина читает и присылает лаунчер (launcher/plugins.js),
// страница свой код подставить не может. Здесь: запуск и остановка плагина, его API и учёт ресурсов.
//
// Главная идея: ВСЁ, что плагин создаёт через API (стили, слушатели, таймеры, наблюдатели, плавающие окна),
// записывается в список «что убрать». Поэтому плагин можно выключить на лету без перезапуска Discord, а
// ошибка в одном плагине не ломает ни остальные плагины, ни интерфейс (каждый вызов обёрнут в try/catch).
//
// Что плагину доступно (объект api): id, name, version, log, css, on, interval, timeout, onElement,
// floating, toast, settings.get/set/onChange, onDispose. Подробно с примерами: docs/PLUGINS.md.
(function () {
  'use strict';
  if (window.__lssPlugins) return;

  const running = new Map();                 // id -> запись запущенного плагина
  let lastList = [];                         // последний список плагинов от лаунчера (для панели)
  const listListeners = new Set();
  const MAX_ERRORS = 25;                     // после стольких ошибок в коллбэках плагин останавливается сам

  const send = (type, data = {}) => {
    try { if (typeof window.lssBridge === 'function') window.lssBridge(JSON.stringify({ type, ...data })); } catch { /* моста ещё нет */ }
  };

  const whenDomReady = () => (document.readyState === 'loading'
    ? new Promise((r) => document.addEventListener('DOMContentLoaded', r, { once: true })) : Promise.resolve());

  // ---------- Свой слой для плавающих окон и уведомлений (тень: стили Discord не мешают) ----------
  let layer = null;
  function getLayer() {
    if (layer) return layer;
    const host = document.createElement('div');
    host.style.cssText = 'position:fixed;inset:0;z-index:2147483000;pointer-events:none;';
    const root = host.attachShadow({ mode: 'closed' });
    const style = document.createElement('style');
    style.textContent = `
      .f { position: fixed; pointer-events: auto; font: 13px/1.4 var(--font-primary, system-ui, sans-serif); color: #e8f5ec; }
      .toasts { position: fixed; left: 50%; bottom: 28px; transform: translateX(-50%); display: flex; flex-direction: column; gap: 8px; align-items: center; }
      .t { background: #101612; border: 1px solid #2f4a38; border-radius: 10px; padding: 8px 14px; font: 13px system-ui, sans-serif; color: #e8f5ec;
           box-shadow: 0 6px 20px rgba(0,0,0,.45); animation: in .18s ease-out; }
      @keyframes in { from { opacity: 0; transform: translateY(8px); } }`;
    const toasts = document.createElement('div');
    toasts.className = 'toasts';
    root.append(style, toasts);
    (document.body || document.documentElement).appendChild(host);
    layer = { root, toasts };
    return layer;
  }

  // ---------- Запуск и остановка ----------

  function fail(rec, where, err) {
    const text = (where ? where + ': ' : '') + String((err && err.message) || err).slice(0, 300);
    rec.error = text;
    rec.errors++;
    console.error('[плагин ' + rec.id + ']', err);
    send('plugin:error', { id: rec.id, text });
    notifyList();
    if (rec.errors >= MAX_ERRORS) stop(rec.id, 'слишком много ошибок: ' + text);
  }

  function stop(id, reason) {
    if (reason) stopped.set(id, reason);
    const rec = running.get(id);
    if (!rec) { if (reason) notifyList(); return; }
    running.delete(id);
    for (const fn of rec.disposers.reverse()) { try { fn(); } catch { /* уборка не должна падать */ } }
    rec.disposers.length = 0;
    notifyList();
  }
  const stopped = new Map();                 // id -> причина аварийной остановки (для панели)

  function makeApi(rec) {
    const guard = (where, fn) => (...a) => { try { return fn(...a); } catch (e) { fail(rec, where, e); } };
    const track = (fn) => { rec.disposers.push(fn); };
    const info = rec.info;

    const api = {
      id: info.id, name: info.manifest.name, version: info.manifest.version,
      log: (...a) => console.log('[плагин ' + info.id + ']', ...a),

      // Стили плагина: api.css('...') → { update(text), remove() }. Убираются при выключении сами.
      css(text) {
        const sheet = new CSSStyleSheet();
        sheet.replaceSync(String(text));
        document.adoptedStyleSheets = [...document.adoptedStyleSheets, sheet];
        const remove = () => { document.adoptedStyleSheets = document.adoptedStyleSheets.filter((s) => s !== sheet); };
        track(remove);
        return { update: (t) => sheet.replaceSync(String(t)), remove };
      },

      // Слушатель события: api.on(document, 'keydown', fn). Снимается при выключении.
      on(target, type, fn, opts) {
        const g = guard('событие ' + type, fn);
        target.addEventListener(type, g, opts);
        track(() => target.removeEventListener(type, g, opts));
      },

      interval(fn, ms) {
        const id = setInterval(guard('таймер', fn), Math.max(50, Number(ms) || 1000));
        track(() => clearInterval(id));
        return id;
      },
      timeout(fn, ms) {
        const id = setTimeout(guard('таймер', fn), Math.max(0, Number(ms) || 0));
        track(() => clearTimeout(id));
        return id;
      },

      // Вызывает cb(элемент) для каждого элемента по селектору: и для уже существующих, и для новых.
      // cb может вернуть функцию уборки: она сработает при выключении плагина.
      onElement(selector, cb) {
        document.querySelector(selector);    // неверный селектор выбросит ошибку сразу, а не втихую
        const seen = new WeakSet();
        const cleanups = [];
        const g = guard('onElement ' + selector, cb);
        const scan = () => {
          for (const el of document.querySelectorAll(selector)) {
            if (seen.has(el)) continue;
            seen.add(el);
            const c = g(el);
            if (typeof c === 'function') cleanups.push(c);
          }
        };
        let queued = false;
        const obs = new MutationObserver(() => {
          if (queued) return;
          queued = true;
          requestAnimationFrame(() => { queued = false; scan(); });
        });
        obs.observe(document.documentElement, { childList: true, subtree: true });
        scan();
        track(() => { obs.disconnect(); for (const c of cleanups) { try { c(); } catch { /* уборка */ } } });
      },

      // Плавающий блок в углу окна: api.floating({corner:'top-right', x:12, y:12}) → { el, remove }.
      // Внутри el плагин сам создаёт содержимое. Стили Discord сюда не попадают.
      floating(opts = {}) {
        const L = getLayer();
        const el = document.createElement('div');
        el.className = 'f';
        const corner = String(opts.corner || 'top-right');
        const x = Number(opts.x ?? 12), y = Number(opts.y ?? 12);
        el.style[corner.includes('left') ? 'left' : 'right'] = x + 'px';
        el.style[corner.includes('bottom') ? 'bottom' : 'top'] = y + 'px';
        L.root.appendChild(el);
        const remove = () => el.remove();
        track(remove);
        return { el, remove };
      },

      // Короткое всплывающее сообщение внизу окна.
      toast(text, ms = 3000) {
        const t = document.createElement('div');
        t.className = 't';
        t.textContent = String(text).slice(0, 200);
        getLayer().toasts.appendChild(t);
        const id = setTimeout(() => t.remove(), Math.min(15000, Math.max(800, Number(ms) || 3000)));
        track(() => { clearTimeout(id); t.remove(); });
      },

      // Настройки плагина. Значения хранит лаунчер (переживают перезапуск). Описание полей в plugin.json
      // сам рисует вкладка «Плагины», поэтому свой интерфейс настроек писать не нужно.
      settings: {
        get: (key, fallback) => (key in rec.values ? rec.values[key] : fallback),
        set(key, value) { setValue(rec.id, key, value); },
        onChange(fn) { const g = guard('onChange', fn); rec.changeListeners.add(g); track(() => rec.changeListeners.delete(g)); },
      },

      // Любая своя уборка при выключении плагина.
      onDispose(fn) { track(guard('onDispose', fn)); },
    };
    return Object.freeze(api);
  }

  // Лаунчер вызывает start(info, function (api) { …код плагина… }).
  async function start(info, fn) {
    stop(info.id);
    stopped.delete(info.id);
    const rec = { id: info.id, info, values: { ...info.values }, disposers: [], changeListeners: new Set(), error: '', errors: 0 };
    running.set(info.id, rec);
    notifyList();
    await whenDomReady();
    if (running.get(info.id) !== rec) return;            // за время ожидания плагин остановили
    try {
      const api = makeApi(rec);
      if (info.css) api.css(info.css);
      fn(api);
    } catch (e) {
      fail(rec, 'запуск', e);
      stop(info.id, 'ошибка запуска: ' + rec.error);
    }
  }

  // Изменение настройки: из панели или из api.settings.set. Сохраняет лаунчер (он проверяет значение).
  function setValue(id, key, value) {
    const rec = running.get(id);
    if (rec) {
      rec.values[key] = value;
      for (const fn of [...rec.changeListeners]) fn(key, value);
    }
    const item = lastList.find((p) => p.id === id);
    if (item) item.values = { ...item.values, [key]: value };
    send('plugin:storage', { id, key, value });
  }

  function notifyList() { for (const fn of [...listListeners]) { try { fn(lastList); } catch { /* панель */ } } }

  window.__lssPlugins = {
    start, stop,
    // Лаунчер сообщает, что код плагина не удалось даже запустить (синтаксическая ошибка).
    fail(id, text) { stop(id, text); },
    setValue,
    setList(list) { lastList = Array.isArray(list) ? list : []; notifyList(); },
    onList(fn) { listListeners.add(fn); fn(lastList); },
    // Состояние в странице: идёт ли плагин, последняя ошибка, причина аварийной остановки.
    runtime: (id) => {
      const rec = running.get(id);
      return { running: !!rec, error: rec ? rec.error : '', stopped: stopped.get(id) || '' };
    },
  };
})();
