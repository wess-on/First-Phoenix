// Заглушка аналитики ВНУТРИ страницы Discord. Вставляется до скриптов Discord.
//
// Зачем: если просто отменять запросы к /science и /metrics, Discord считает отправку неудачной,
// копит события в очереди и повторяет их примерно раз в секунду (мы это видели в логах).
// Здесь запросы подменяются «успешным ответом» ещё до отправки: они не покидают страницу,
// Discord считает событие доставленным, очередь не растёт и повторов нет.
// Параллельно остаётся блокировка на уровне сети (launcher/telemetry.js) как страховка.
(() => {
  if (window.__lssStub) return;

  // Что считаем телеметрией: аналитика и метрики Discord, отчёты об ошибках Sentry.
  const isTelemetry = (raw) => {
    try {
      const u = new URL(raw, location.href);
      return /\/api\/v\d+\/(science|metrics)(\/|$)/.test(u.pathname)
        || /(^|\.)sentry\.io$/.test(u.hostname) || /sentry-cdn\.com$/.test(u.hostname);
    } catch {
      return false;
    }
  };

  const stub = { enabled: true, count: 0 };
  Object.defineProperty(window, '__lssStub', { value: stub, enumerable: false });

  // fetch: вместо запроса сразу возвращаем пустой ответ 204.
  const originalFetch = window.fetch;
  window.fetch = function (input, init) {
    const url = typeof input === 'string' ? input : (input && input.url) || String(input);
    if (stub.enabled && isTelemetry(url)) {
      stub.count += 1;
      return Promise.resolve(new Response(null, { status: 204 }));
    }
    return originalFetch.apply(this, arguments);
  };

  // XMLHttpRequest: адрес подменяется на пустой blob: той же страницы, метод на GET.
  // Запрос «успешно» завершается внутри браузера и в сеть не уходит.
  let emptyBlobUrl = null;
  const originalOpen = XMLHttpRequest.prototype.open;
  XMLHttpRequest.prototype.open = function (method, url, ...rest) {
    if (stub.enabled && isTelemetry(String(url))) {
      stub.count += 1;
      if (!emptyBlobUrl) emptyBlobUrl = URL.createObjectURL(new Blob([''], { type: 'application/json' }));
      return originalOpen.call(this, 'GET', emptyBlobUrl, ...rest);
    }
    return originalOpen.call(this, method, url, ...rest);
  };

  // sendBeacon: «отправлено».
  if (navigator.sendBeacon) {
    const originalBeacon = navigator.sendBeacon.bind(navigator);
    navigator.sendBeacon = function (url, data) {
      if (stub.enabled && isTelemetry(String(url))) { stub.count += 1; return true; }
      return originalBeacon(url, data);
    };
  }

  // Раз в 30 секунд сообщаем лаунчеру, сколько запросов заглушено (для лога и аудита).
  let lastReported = 0;
  setInterval(() => {
    if (stub.count !== lastReported && typeof window.lssBridge === 'function') {
      lastReported = stub.count;
      try { window.lssBridge(JSON.stringify({ type: 'stub', count: stub.count })); } catch { /* привязка недоступна */ }
    }
  }, 30000);

  // Перехват кнопки «Свернуть» (минусик): на Hyprland scratchpad стандартный minimize Electron
  // замораживает отрисовку окна вместо скрытия. Перехватываем клик и вызов API,
  // отправляя событие в лаунчер для плавного скрытия шторки Hyprland.
  function notifyMinimize() {
    if (typeof window.lssBridge === 'function') {
      try {
        window.lssBridge(JSON.stringify({ type: 'window:minimize' }));
      } catch { /* привязка недоступна */ }
    }
  }

  function hookNativeMinimize() {
    try {
      if (window.DiscordNative && window.DiscordNative.window && !window.DiscordNative.window.__lssMinHooked) {
        window.DiscordNative.window.__lssMinHooked = true;
        window.DiscordNative.window.minimize = function () {
          notifyMinimize();
        };
        return true;
      }
    } catch { /* ignore */ }
    return false;
  }

  try {
    let nativeObj = window.DiscordNative;
    Object.defineProperty(window, 'DiscordNative', {
      configurable: true,
      enumerable: true,
      get() { return nativeObj; },
      set(val) {
        nativeObj = val;
        hookNativeMinimize();
      }
    });
  } catch { /* ignore */ }

  const minHookInterval = setInterval(() => {
    if (hookNativeMinimize()) clearInterval(minHookInterval);
  }, 300);

  function findMinimizeButton(target) {
    if (!target || typeof target.closest !== 'function') return null;
    const byAria = target.closest('[aria-label="Свернуть"], [aria-label="Minimize"], [aria-label*="вернуть"], [aria-label*="inimize"]');
    if (byAria) return byAria;

    const winBtn = target.closest('[class*="winButton_"], [class*="winButtonMin_"], [class*="winButtonMinimize_"]');
    if (winBtn) {
      if (winBtn.matches('[class*="winButtonClose_"]') || (winBtn.getAttribute('aria-label') || '').match(/(закрыть|close)/i)) {
        return null;
      }
      if ((winBtn.getAttribute('aria-label') || '').match(/(развернуть|maximize)/i)) {
        return null;
      }
      if (winBtn.querySelector('rect[height="1"], line, rect[y="6"], rect[y="5"]')) {
        return winBtn;
      }
    }
    return null;
  }

  window.addEventListener('click', (e) => {
    const btn = findMinimizeButton(e.target);
    if (!btn) return;

    e.preventDefault();
    e.stopPropagation();
    e.stopImmediatePropagation();
    notifyMinimize();
  }, true);
})();
