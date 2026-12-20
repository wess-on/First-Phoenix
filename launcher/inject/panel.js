// Скрипт, который лаунчер вставляет в страницу официального Discord (основной мир страницы).
// Подключает тему (CSS), применяет настройки (переменные, фон, обои, эффекты) и рисует
// кнопку ⚙ с панелью. Связь с лаунчером идёт через window.lssBridge: это функция-«привязка»
// CDP (Runtime.addBinding), вызов уходит в процесс лаунчера.
//
// ВАЖНО: скрипт работает в том же мире, что и код Discord, поэтому лаунчер принимает от него
// только проверенные значения (см. src/shared/schema.js) и ограничивает размеры данных.
(() => {
  if (window.__lss) return; // защита от двойной вставки

  // ---------- Связь с лаунчером ----------
  const send = (type, data = {}) => {
    try { window.lssBridge(JSON.stringify({ type, ...data })); } catch { /* привязка ещё не готова */ }
  };

  // ---------- Состояние ----------
  let settings = null;        // ИТОГОВЫЕ настройки: общие + переопределения текущего сервера
  let globalSettings = null;  // общие настройки (то, что хранит лаунчер)
  let scope = null;           // что открыто: id сервера, 'dm' (личные сообщения) или null (прочие страницы)
  let defaults = null;
  let wallpaperData = null; // data:-URL статичной картинки фона (или null)
  let liveUrl = null;       // URL живых обоев (blob: для видео, data: для GIF)
  let liveEl = null;        // элемент <video> / <img> живых обоев
  let host = null;
  let panel = null;
  let fx = null;            // элементы эффектов внутри панели: { canvas, cursor }
  const controls = {};      // ключ настройки -> функция обновления элемента управления

  const themeSheet = new CSSStyleSheet(); // файл темы из themes/
  const varsSheet = new CSSStyleSheet();  // переменные и правила из настроек (перебивают тему)
  let sheetsAttached = false;

  // ---------- Хранилище живых обоев (IndexedDB страницы) ----------
  // Видео и GIF могут быть большими, поэтому лежат не в настройках лаунчера, а в IndexedDB
  // хранилища Discord (отдельная база lss-ds). Другие данные Discord там не затрагиваются.
  const idb = () => new Promise((resolve, reject) => {
    const req = indexedDB.open('lss-ds', 1);
    req.onupgradeneeded = () => req.result.createObjectStore('media');
    req.onsuccess = () => resolve(req.result);
    req.onerror = () => reject(req.error);
  });
  const idbRun = async (mode, fn) => {
    const db = await idb();
    return new Promise((resolve, reject) => {
      const tx = db.transaction('media', mode);
      const request = fn(tx.objectStore('media'));
      tx.oncomplete = () => { db.close(); resolve(request.result); };
      tx.onerror = () => { db.close(); reject(tx.error); };
    });
  };
  const idbPut = (key, value) => idbRun('readwrite', (s) => s.put(value, key));
  const idbGet = (key) => idbRun('readonly', (s) => s.get(key));
  const idbDel = (key) => idbRun('readwrite', (s) => s.delete(key));

  // ---------- Цвет ----------

  // Подбор цвета текста на акценте: яркий акцент → тёмный текст, тёмный → белый.
  function readableTextOn(hex) {
    const n = parseInt(hex.slice(1), 16);
    const [r, g, b] = [(n >> 16) & 255, (n >> 8) & 255, n & 255];
    return (0.299 * r + 0.587 * g + 0.114 * b) / 255 > 0.55 ? '#06110b' : '#ffffff';
  }

  function rgbToHsv(r, g, b) {
    r /= 255; g /= 255; b /= 255;
    const max = Math.max(r, g, b);
    const d = max - Math.min(r, g, b);
    let h = 0;
    if (d) {
      if (max === r) h = ((g - b) / d) % 6;
      else if (max === g) h = (b - r) / d + 2;
      else h = (r - g) / d + 4;
      h *= 60;
      if (h < 0) h += 360;
    }
    return [h, max ? d / max : 0, max];
  }

  function hsvToHex(h, s, v) {
    const c = v * s;
    const x = c * (1 - Math.abs(((h / 60) % 2) - 1));
    const m = v - c;
    let rgb;
    if (h < 60) rgb = [c, x, 0];
    else if (h < 120) rgb = [x, c, 0];
    else if (h < 180) rgb = [0, c, x];
    else if (h < 240) rgb = [0, x, c];
    else if (h < 300) rgb = [x, 0, c];
    else rgb = [c, 0, x];
    return '#' + rgb.map((n) => Math.round((n + m) * 255).toString(16).padStart(2, '0')).join('');
  }

  // Доминирующий яркий цвет картинки: уменьшаем до 48x48, раскладываем пиксели по 24 корзинам
  // оттенков с весом «насыщенность × яркость» (серые и тёмные пиксели не в счёт) и берём лучшую.
  function accentFromSource(source) {
    const canvas = document.createElement('canvas');
    canvas.width = 48; canvas.height = 48;
    const ctx = canvas.getContext('2d', { willReadFrequently: true });
    ctx.drawImage(source, 0, 0, 48, 48);
    const px = ctx.getImageData(0, 0, 48, 48).data;
    const buckets = Array.from({ length: 24 }, () => ({ w: 0, h: 0, s: 0, v: 0 }));
    for (let i = 0; i < px.length; i += 4) {
      const [h, s, v] = rgbToHsv(px[i], px[i + 1], px[i + 2]);
      if (s < 0.25 || v < 0.25) continue;
      const w = s * v;
      const b = buckets[Math.floor(h / 15) % 24];
      b.w += w; b.h += h * w; b.s += s * w; b.v += v * w;
    }
    const best = buckets.reduce((a, b) => (b.w > a.w ? b : a));
    if (best.w === 0) return '#e5e7eb'; // чёрно-белая картинка: нейтральный светлый акцент
    // Усиливаем насыщенность и яркость, чтобы акцент читался на тёмном фоне.
    return hsvToHex(best.h / best.w, Math.min(1, Math.max(0.55, best.s / best.w)), Math.min(1, Math.max(0.85, best.v / best.w)));
  }

  async function accentFromCurrentMedia() {
    if (liveEl && settings.liveWallpaper) return accentFromSource(liveEl);
    if (wallpaperData) {
      const img = new Image();
      img.src = wallpaperData;
      await img.decode();
      return accentFromSource(img);
    }
    return null;
  }

  // ---------- Готовые стили ----------
  let PRESET_STYLES = [];

  // ---------- Применение настроек ----------

  // Слои фона (CSS-градиенты). 'chat': чат и участники, 'side': серверы и панель пользователя.
  // Размер слоя пишется прямо в слой («0 0 / 32px 32px»): мы кладём их в «крючки» Discord
  // --background-gradient-*, где отдельного background-size у нас нет.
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

  // Системные шрифты (внешние не грузим).
  const FONTS = {
    discord: null,
    segoe: "'Segoe UI', system-ui, sans-serif",
    trebuchet: "'Trebuchet MS', sans-serif",
    georgia: 'Georgia, serif',
    consolas: "Consolas, 'Cascadia Mono', monospace",
    custom: "'LssCustom', 'Segoe UI', sans-serif", // шрифт из файла (см. «Свой шрифт»)
  };

  // Все значения идут с !important: после входа Discord догружает стили с темами, и без
  // !important при равной специфичности побеждали бы они.
  function applySettings(s) {
    const bg = BG_STYLES[s.bgStyle] || BG_STYLES.flat;
    const font = FONTS[s.font];
    const useLive = !!(s.liveWallpaper && liveUrl);
    const wp = useLive || !!(s.wallpaper && wallpaperData);

    // При обоях берём «сплошной» цвет из темы (--lss-solid-*), а не --background-base-*:
    // их мы ниже сами делаем полупрозрачными, и иначе прозрачность применилась бы дважды.
    const pane = (name) => (wp
      ? `color-mix(in srgb, var(--lss-solid-${name}) ${s.panelAlpha}%, transparent)`
      : `var(--background-base-${name})`);

    // Затемнение картинки: тёмная вуаль поверх неё. Так любая картинка не мешает читать текст,
    // а области без собственного фона выглядят так же, как остальные.
    const dim = `linear-gradient(rgba(0, 0, 0, ${s.wallpaperDim / 100}), rgba(0, 0, 0, ${s.wallpaperDim / 100}))`;
    // Цвет-подложка (#000) в шорткате background может стоять только в ПОСЛЕДНЕМ слое.
    // Для живых обоев (видео лежит позади всего окна) остаётся только вуаль.
    const picture = !wp ? '' : (useLive ? dim : `${dim}, url("${wallpaperData}") center / cover no-repeat #000`);

    // С обоями ВСЕ базовые фоны Discord становятся полупрозрачными: так картинка видна на любых
    // страницах. Всплывающие окна и меню используют --background-surface-*, они остаются непрозрачными.
    const translucentBase = wp ? `
      --background-base-lowest: ${pane('lowest')} !important;
      --background-base-lower: ${pane('lower')} !important;
      --background-base-low: ${pane('low')} !important;` : '';

    // «Крючки» Discord: их читают внутренние блоки чата, участников, серверов, панели пользователя,
    // полосы заголовка и поиска: background: var(--background-gradient-X, запасной цвет).
    // Если включена «тема клиента» Discord, она подставляет сюда свои непрозрачные градиенты.
    const hooks = (bg.chat || bg.side || wp) ? `
      --background-gradient-chat: ${bg.chat ? bg.chat + ', ' : ''}${pane('lower')} !important;
      --background-gradient-high: ${bg.side ? bg.side + ', ' : ''}${pane('lowest')} !important;
      --background-gradient-highest: ${bg.side ? bg.side + ', ' : ''}${pane('low')} !important;
      --background-gradient-lower: ${pane('lower')} !important;
      --background-gradient-lowest: ${pane('lowest')} !important;
      --background-gradient-low: ${wp ? 'color-mix(in srgb, var(--input-background-default) 75%, transparent)' : 'var(--input-background-default)'} !important;` : '';

    // Картинка на фон окна + прозрачность внешних контейнеров, чтобы её было видно сквозь панели.
    const wallpaperCss = wp ? `
      html { background: ${useLive ? '#000' : picture.replace('no-repeat', 'no-repeat fixed')} !important; }
      /* Собственный слой фона Discord (включается его «темой клиента») рисует свой градиент
         поверх html и закрывает картинку: подменяем его фон на нашу картинку. */
      :root div[class^="bg_"][class*="theme-"],
      :root div[class*=" bg_"][class*="theme-"] { background: ${picture} !important; }
      body, [class*="appMount_"], [class*="app_"], [class*="appAsidePanelWrapper_"], [class*="notAppAsidePanel_"] {
        background: transparent !important;
      }
      :root:root { --app-frame-background: transparent !important; }` : '';

    // Колонка каналов берёт фон напрямую (без «крючка»).
    const sidebarCss = `
      :root [class*="sidebar_"] {
        ${bg.side ? `background-image: ${bg.side} !important;` : ''}
        ${wp ? `background-color: ${pane('lowest')} !important;` : ''}
      }`;

    // Вложенные блоки колонок (sidebar → nav → scroller) имеют каждый свой полупрозрачный фон
    // и накладывались друг на друга (0.7 × 3 → почти непрозрачно). Заливку оставляем только
    // у внешнего блока, внутренние делаем прозрачными.
    const nestedFix = `
      [class*="sidebar_"] [class*="scroller_"], [class*="sidebar_"] nav, [class*="sidebar_"] [class*="sidebarList_"] {
        background: transparent !important;
      }
      ${wp ? `/* Список серверов: «тема клиента» Discord кладёт на него затемнение rgba(0,0,0,.7).
         Заменяем его одним нашим слоем, как у остальных панелей. */
      [class*="tree_"] { background: ${bg.side ? bg.side + ', ' : ''}${pane('lowest')} !important; }` : ''}`;

    // Плашка «Режим стримера включён» у Discord жёстко фиолетовая: красим в акцент.
    const noticeCss = `
      [class*="colorStreamerMode_"] { background: var(--lss-accent) !important; color: var(--lss-on-accent) !important; }`;

    // Плавные эффекты: transition на наведение и пульсация значков непрочитанного.
    // Пульсация идёт через drop-shadow, а не transform: у значков свои позиционирующие transform.
    const animCss = s.animations ? `
      [class*="interactive_"] { transition: transform 0.15s ease, background-color 0.15s ease; }
      [class*="interactive_"]:hover { transform: translateX(3px); }
      [class*="listItem_"] { transition: transform 0.2s cubic-bezier(0.3, 1.6, 0.5, 1); }
      [class*="listItem_"]:hover { transform: scale(1.06); }
      [class*="button_"]:active { transform: scale(0.97); }
      [class*="lowerBadge_"], [class*="upperBadge_"] { animation: lss-pulse 2.4s ease-in-out infinite; }
      @keyframes lss-pulse {
        0%, 100% { filter: drop-shadow(0 0 0 transparent); }
        50% { filter: drop-shadow(0 0 6px var(--lss-accent)); }
      }` : '';

    // Переливающаяся рамка поля ввода (маска-кольцо + бегущий градиент) и подсветка активного канала.
    const borderCss = s.borderAnim ? `
      [class*="channelTextArea_"] { position: relative; }
      [class*="channelTextArea_"]::after {
        content: ''; position: absolute; inset: 0; border-radius: inherit; padding: 1.5px; pointer-events: none;
        background: linear-gradient(90deg, var(--lss-accent), color-mix(in srgb, var(--lss-accent) 40%, #7c3aed),
          color-mix(in srgb, var(--lss-accent) 50%, #22d3ee), var(--lss-accent)) 0 0 / 300% 100%;
        -webkit-mask: linear-gradient(#000 0 0) content-box, linear-gradient(#000 0 0);
        -webkit-mask-composite: xor; mask-composite: exclude;
        opacity: 0.85; animation: lss-border 6s linear infinite;
      }
      @keyframes lss-border { to { background-position: 300% 0; } }
      [class*="interactive_"][class*="selected_"] {
        box-shadow: inset 3px 0 0 var(--lss-accent), 0 0 18px color-mix(in srgb, var(--lss-accent) calc(var(--lss-glow) * 18%), transparent) !important;
      }` : '';

    // «Стекло»: размытие того, что лежит за полупрозрачными панелями (картинка, видео).
    const glassCss = s.glassPanes ? `
      [class*="sidebar_"], [class*="tree_"], [class*="chatContent_"], [class*="themed_"],
      [class*="peopleColumn_"], [class*="nowPlayingColumn_"], [class*="members_"] {
        -webkit-backdrop-filter: blur(var(--lss-blur)) saturate(130%); backdrop-filter: blur(var(--lss-blur)) saturate(130%);
      }` : '';

    // ----- Карточка профиля (отдельно от остального интерфейса) -----
    // Серый корпус карточки это слой overlay, он берёт цвет из --user-profile-overlay-background,
    // а внутренний градиент строится из --profile-gradient-start/end (цвета ВАШЕЙ темы профиля).
    // Баннер, аватар, рамка аватара и эффекты лежат в отдельных элементах: их не трогаем.
    const pa = s.profileAlpha;
    const own = s.profileOwnColors;
    const mixLower = `color-mix(in srgb, var(--lss-accent) 12%, var(--lss-solid-lower))`;
    const pStart = own ? 'var(--profile-gradient-start, var(--lss-solid-lower))' : mixLower;
    const pEnd = own ? 'var(--profile-gradient-end, var(--lss-solid-lower))' : mixLower;
    const pPrimary = own ? 'var(--profile-gradient-primary-color, var(--lss-solid-lower))' : mixLower;
    const pSecondary = own ? 'var(--profile-gradient-secondary-color, var(--lss-solid-lower))' : mixLower;
    const pModalBg = own ? 'var(--profile-gradient-modal-background-color, var(--lss-solid-lower))' : mixLower;
    const tint = (c, a) => `color-mix(in srgb, ${c} ${a}%, transparent)`;
    const card = '.user-profile-popout, .user-profile-modal-v2, .user-profile-sidebar';
    const profileVars = s.profileGlass ? `
        --user-profile-overlay-background: ${tint('var(--lss-solid-lower)', pa)} !important;
        --user-profile-overlay-background-hover: ${tint('var(--lss-accent)', 14)} !important;
        --user-profile-toolbar-background: ${tint('var(--lss-solid-lower)', pa)} !important;
        --user-profile-activity-toolbar-background: ${tint('var(--lss-solid-lower)', pa)} !important;
        --profile-gradient-section-box: ${tint('#000', Math.round(pa * 0.5))} !important;
        --profile-gradient-overlay: ${tint('#000', Math.round(pa * 0.6))} !important;
        --profile-gradient-note-background: ${tint('#000', Math.round(pa * 0.35))} !important;
        --profile-gradient-role-pill-background: ${tint('var(--lss-solid-lower)', pa)} !important;` : '';
    const profileCss = s.profileGlass ? `
      /* внешний фон карточки: цвета вашей темы профиля (или акцент), но полупрозрачные */
      .custom-user-profile-theme {
        background: linear-gradient(${tint(pPrimary, pa)}, ${tint(pSecondary, pa)}) !important;
      }
      .custom-user-profile-theme.user-profile-modal-v2 { background: ${tint(pModalBg, pa)} !important; }
      ${card.split(', ').map((c) => `${c}:not(.custom-user-profile-theme)`).join(', ')} {
        background: ${tint('var(--lss-solid-lower)', pa)} !important;
      }
      /* внутренний слой: тот же градиент, но прозрачный, чтобы фоны не накладывались */
      ${card.split(', ').map((c) => `${c} [class*="inner_"]`).join(', ')} {
        background: linear-gradient(${tint(pStart, pa)}, ${tint(pEnd, pa)}) !important;
      }
      ${card.split(', ').map((c) => `${c} [class*="overlay_"]`).join(', ')} {
        background: ${tint('var(--lss-solid-lower)', pa)} !important;
      }
      /* стекло: размытие того, что лежит за карточкой */
      ${card} { -webkit-backdrop-filter: blur(${s.profileBlur}px) saturate(130%); backdrop-filter: blur(${s.profileBlur}px) saturate(130%); }
      ${s.profileBorder ? `${card} { box-shadow: 0 0 0 1px var(--border-normal), 0 8px 28px rgba(0,0,0,.45), 0 0 26px color-mix(in srgb, var(--lss-accent) calc(var(--lss-glow) * 20%), transparent) !important; }` : ''}` : '';

    // «Убрать лишнее»: правила скрытия. Вкладки и карточку заданий скрывает скрипт ниже
    // (атрибут data-lss-hide), остальное закрывается по стабильным именам классов.
    const hideCss = [
      s.hideActiveNow && '[class*="nowPlayingColumn_"] { display: none !important; }',
      s.hideStreamerBanner && '[class*="colorStreamerMode_"] { display: none !important; }',
      s.hideGiftButton && '[class*="giftButton_"] { display: none !important; }',
      '[data-lss-hide] { display: none !important; }',
    ].filter(Boolean).join('\n');

    // ----- Аватарки: форма и рамка -----
    // Устройство аватарки у Discord (списки, профиль): <div> нужного размера → <svg> (шире аватарки:
    // место под значок статуса) → <foreignObject mask> с <div> (сама аватарка) + <rect> значка статуса.
    // Раньше рамка рисовалась вокруг всего <svg>, поэтому была овальной и смещённой. Теперь рамка и
    // эффекты рисуются на <div> самой аватарки: он строго по её размеру, так что кольцо концентрично.
    // Рамки и формы применяем только к аватаркам пользователей (в адресе картинки есть /avatars/),
    // а не к иконкам серверов.
    const AV = 'foreignObject[mask]:has(img[src*="/avatars/"])';
    const shapeR = { round: '50%', squircle: '32%', square: '6px' }[s.avatarShape];
    const frameOn = s.avatarFrame !== 'original';
    const R = shapeR || '50%';
    // Маску (круглую обрезку с вырезом под статус) снимаем, только если без этого не обойтись:
    // для другой формы или чтобы рамка была видна снаружи. Значок статуса при этом остаётся.
    // Для формы «Круг» маска не нужна: аватарки и так круглые.
    // «Без рамки» только прячет родную рамку: маска остаётся, и вырез под значок статуса тоже.
    const needGeometry = (frameOn && s.avatarFrame !== 'none') || s.avatarShape === 'squircle' || s.avatarShape === 'square';
    const shapeCss = needGeometry ? `
      /* без вложенного :has() (оно недопустимо): svg, внутри которого есть аватарка пользователя */
      svg:has(> foreignObject[mask] img[src*="/avatars/"]) { overflow: visible !important; }
      /* Свечение и внешние кольца обрезались квадратом по границам обёртки аватарки: снимаем обрезку
         с двух ближайших предков svg (только их, иначе поедет прокрутка страницы). */
      :is(div, span):has(> svg > foreignObject[mask] img[src*="/avatars/"]),
      :is(div, span):has(> :is(div, span) > svg > foreignObject[mask] img[src*="/avatars/"]) { overflow: visible !important; clip-path: none !important; contain: none !important; }
      ${AV} { overflow: visible !important; mask: none !important; -webkit-mask: none !important; }
      ${AV} > div { position: relative !important; border-radius: ${R} !important; }
      ${AV} img, img[class*="avatar_"][src*="/avatars/"] { border-radius: ${R} !important; }` : '';

    // Рамки на самой аватарке. Анимации с вращением строятся на @property (угол градиента).
    // Рамка рисуется на внешней обёртке (обычный <div> ровно по размеру аватарки), а не внутри <svg>:
    // содержимое foreignObject Chrome обрезает по его границам даже при overflow: visible, из-за чего
    // кольцо получалось срезанным сверху-слева и смещённым.
    const stack = 'div:has(> svg > foreignObject[mask] img[src*="/avatars/"])';
    const msgImg = 'img[class*="avatar_"][src*="/avatars/"]:not(foreignObject img)'; // аватарки в сообщениях (без маски)
    const ringMask = `-webkit-mask: linear-gradient(#000 0 0) content-box, linear-gradient(#000 0 0); -webkit-mask-composite: xor; mask-composite: exclude;`;
    const ACC2 = 'color-mix(in srgb, var(--lss-accent) 45%, #7c3aed)';
    const pseudo = (which, css) => `${stack}::${which} { content: ''; position: absolute; pointer-events: none; border-radius: ${R}; ${css} }`;
    const FRAMES = {
      ring: `${stack} { box-shadow: 0 0 0 2px var(--lss-accent) !important; } ${msgImg} { box-shadow: 0 0 0 2px var(--lss-accent) !important; }`,
      glow: `${stack}, ${msgImg} { box-shadow: 0 0 0 2px var(--lss-accent), 0 0 10px var(--lss-accent), 0 0 22px color-mix(in srgb, var(--lss-accent) 55%, transparent) !important; }`,
      double: `${stack}, ${msgImg} { box-shadow: 0 0 0 2px var(--lss-solid-lowest), 0 0 0 4px var(--lss-accent) !important; }`,
      dashed: `${stack}, ${msgImg} { outline: 2px dashed var(--lss-accent) !important; outline-offset: 2px !important; }`,
      rainbow: `${stack}, ${msgImg} { outline: 2px solid #ff4d8d !important; outline-offset: 2px !important; animation: lss-rainbow 5s linear infinite !important; }`,
      // Вращающееся сияние: градиентное кольцо, бегущее по кругу.
      spin: `${pseudo('before', `inset: -4px; padding: 3px; ${ringMask}
          background: conic-gradient(from var(--lss-a), var(--lss-accent), transparent 30%, ${ACC2} 55%, transparent 80%, var(--lss-accent));
          animation: lss-angle 2.6s linear infinite; filter: drop-shadow(0 0 4px var(--lss-accent));`)}
        ${msgImg} { outline: 2px solid var(--lss-accent) !important; outline-offset: 2px !important; animation: lss-halo 2s ease-in-out infinite !important; }`,
      // Искры: точки света, вращающиеся вокруг аватарки.
      sparks: `${pseudo('before', `inset: -2px; box-shadow: 0 0 0 1.5px color-mix(in srgb, var(--lss-accent) 60%, transparent);`)}
        ${pseudo('after', `inset: -7px; animation: lss-orbit 3.2s linear infinite;
          background:
            radial-gradient(circle at 50% 0%, #fff 0 2px, var(--lss-accent) 2px 3.5px, transparent 4.5px),
            radial-gradient(circle at 100% 50%, var(--lss-accent) 0 2px, transparent 3.5px),
            radial-gradient(circle at 50% 100%, #fff 0 1.5px, ${ACC2} 1.5px 3px, transparent 4px),
            radial-gradient(circle at 0% 50%, var(--lss-accent) 0 1.5px, transparent 3px);`)}
        ${msgImg} { box-shadow: 0 0 0 2px var(--lss-accent), 0 0 12px var(--lss-accent) !important; }`,
      // Пламя: толстое тёплое кольцо с мерцанием.
      flame: `${pseudo('before', `inset: -5px; padding: 4px; ${ringMask}
          background: conic-gradient(from var(--lss-a), #ff3d00, #ffb300, #ff6d00, #ffd600, #ff3d00);
          animation: lss-angle 1.8s linear infinite, lss-flicker 0.7s ease-in-out infinite alternate; filter: blur(0.6px) drop-shadow(0 0 5px #ff6d00);`)}
        ${msgImg} { box-shadow: 0 0 0 2px #ff9100, 0 0 12px #ff3d00 !important; animation: lss-flicker 0.7s ease-in-out infinite alternate !important; }`,
      // Гало: мягкое пульсирующее свечение акцентного цвета.
      halo: `${stack}, ${msgImg} { box-shadow: 0 0 0 2px var(--lss-accent), 0 0 14px var(--lss-accent) !important; animation: lss-halo 2s ease-in-out infinite !important; }`,
    };
    const frameCss = !frameOn ? '' : `
      /* родная рамка Discord вырезается: вместо неё рисуется выбранная (или никакая) */
      [class*="avatarDecoration_"], [class*="avatarDecorationContainer_"], [class*="avatarDecorationImage_"] { display: none !important; }
      ${stack} { position: relative !important; border-radius: ${R} !important; }
      ${FRAMES[s.avatarFrame] || ''}
      @property --lss-a { syntax: '<angle>'; inherits: false; initial-value: 0deg; }
      @keyframes lss-angle { to { --lss-a: 360deg; } }
      @keyframes lss-orbit { to { transform: rotate(360deg); } }
      @keyframes lss-flicker { from { opacity: 0.8; } to { opacity: 1; } }
      @keyframes lss-halo { 0%, 100% { box-shadow: 0 0 0 2px var(--lss-accent), 0 0 6px var(--lss-accent); } 50% { box-shadow: 0 0 0 3px var(--lss-accent), 0 0 20px var(--lss-accent); } }
      @keyframes lss-rainbow {
        0% { outline-color: #ff4d8d; } 20% { outline-color: #ffb84d; } 40% { outline-color: #8dff4d; }
        60% { outline-color: #4dd2ff; } 80% { outline-color: #a24dff; } 100% { outline-color: #ff4d8d; }
      }`;


    // ----- Вид сообщений -----
    // «Пузыри»: у каждого сообщения своя плашка вокруг текста. «Карточки»: плашка на всю ширину строки.
    const messageCss = s.messageStyle === 'bubbles' ? `
      [class*="cozyMessage_"] [class*="contents_"] {
        background: color-mix(in srgb, var(--lss-accent) 9%, transparent) !important;
        border-radius: var(--radius-lg) !important; padding: 7px 14px !important;
        width: fit-content !important; max-width: min(100%, 780px) !important;
        box-shadow: inset 0 0 0 1px var(--border-subtle);
      }` : s.messageStyle === 'cards' ? `
      [class*="cozyMessage_"] {
        background: color-mix(in srgb, var(--lss-accent) 5%, transparent) !important;
        border-radius: var(--radius-lg) !important; margin: 3px 12px !important;
        box-shadow: inset 0 0 0 1px var(--border-subtle);
      }` : '';

    // ----- Подсветка говорящих в голосовом канале (по умолчанию у Discord зелёная рамка) -----
    const speakingCss = {
      ring: '[class*="speaking_"] { box-shadow: 0 0 0 2px var(--lss-accent) !important; }',
      pulse: `[class*="speaking_"] { box-shadow: 0 0 0 2px var(--lss-accent) !important; animation: lss-speak 1.1s ease-in-out infinite !important; }
        @keyframes lss-speak { 0%, 100% { box-shadow: 0 0 0 2px var(--lss-accent); } 50% { box-shadow: 0 0 0 4px var(--lss-accent), 0 0 14px color-mix(in srgb, var(--lss-accent) 70%, transparent); } }`,
      neon: '[class*="speaking_"] { box-shadow: 0 0 0 2px var(--lss-accent), 0 0 12px var(--lss-accent), 0 0 28px color-mix(in srgb, var(--lss-accent) 60%, transparent) !important; }',
    }[s.speakingStyle] || '';

    varsSheet.replaceSync(`
      :root:root, .theme-dark.theme-dark, .theme-darker.theme-darker, .theme-light.theme-light {
        --lss-accent: ${s.accent} !important;
        --lss-on-accent: ${readableTextOn(s.accent)} !important;
        --lss-radius: ${s.radius}px !important;
        --lss-blur: ${s.blur}px !important;
        --lss-glow: ${s.glow ? 1 : 0} !important;
        --lss-tint: ${s.tint} !important;
        ${font ? `--font-primary: ${font} !important;` : ''}${translucentBase}${hooks}${profileVars}
      }${wallpaperCss}${sidebarCss}${nestedFix}${noticeCss}${animCss}${borderCss}${glassCss}${profileCss}${shapeCss}${frameCss}${messageCss}${speakingCss}${hideCss}`);

    if (!sheetsAttached) {
      document.adoptedStyleSheets = [...document.adoptedStyleSheets, themeSheet, varsSheet];
      sheetsAttached = true;
    }
    if (window.__lssStub) window.__lssStub.enabled = s.stubAnalytics; // заглушка аналитики (inject/stub.js)
    if (host) {
      host.dataset.corner = s.corner;
      host.dataset.fab = s.showFab ? '1' : '0';
      host.dataset.fx = s.liveGlow ? '1' : '0';
    }
    syncEffects();
    syncHides(s);
  }

  // ---------- Живые обои ----------

  function unmountLive() {
    if (liveEl) { liveEl.remove(); liveEl = null; }
    if (liveUrl && liveUrl.startsWith('blob:')) URL.revokeObjectURL(liveUrl);
    liveUrl = null;
  }

  // Видео (.webm) играет через blob:-URL, GIF показывается как data:-URL (CSP Discord разрешает
  // data: в изображениях). Элемент лежит позади всего окна (z-index: -1), прозрачные панели
  // Discord показывают его насквозь.
  function mountLive(blob, dataUrl) {
    unmountLive();
    const isVideo = blob.type.startsWith('video/');
    if (isVideo) {
      liveUrl = URL.createObjectURL(blob);
      liveEl = document.createElement('video');
      liveEl.muted = true; liveEl.loop = true; liveEl.autoplay = true; liveEl.playsInline = true;
    } else {
      liveUrl = dataUrl;
      liveEl = document.createElement('img');
    }
    liveEl.src = liveUrl;
    liveEl.style.cssText = 'position:fixed;inset:0;width:100vw;height:100vh;object-fit:cover;z-index:-1;pointer-events:none';
    document.documentElement.prepend(liveEl);
    if (isVideo) liveEl.play().catch(() => {});
  }

  const readAsDataUrl = (file) => new Promise((resolve, reject) => {
    const r = new FileReader();
    r.onload = () => resolve(r.result);
    r.onerror = () => reject(r.error);
    r.readAsDataURL(file);
  });

  // Выбор файла живых обоев: проверяем формат и размер, сохраняем в IndexedDB, показываем.
  async function setLive(file) {
    if (!file) return 'нет файла';
    const isVideo = file.type.startsWith('video/');
    if (!isVideo && file.type !== 'image/gif') return 'нужен .webm или .gif';
    if (isVideo && !document.createElement('video').canPlayType(file.type)) {
      return 'формат не поддерживается (в Discord играет .webm)';
    }
    if (file.size > 150 * 1024 * 1024) return 'файл больше 150 МБ';
    const dataUrl = isVideo ? null : await readAsDataUrl(file);
    await idbPut('live', file);
    mountLive(file, dataUrl);
    globalSettings = { ...globalSettings, liveWallpaper: true };
    settings = effective();
    send('set', { patch: { liveWallpaper: true } });
    applySettings(settings);
    if (settings.autoAccent) setTimeout(autoAccentNow, 800);
    return 'включены';
  }

  async function clearLive() {
    unmountLive();
    await idbDel('live').catch(() => {});
    globalSettings = { ...globalSettings, liveWallpaper: false };
    settings = effective();
    send('set', { patch: { liveWallpaper: false } });
    applySettings(settings);
  }

  async function loadLiveFromStorage() {
    try {
      const file = await idbGet('live');
      if (!file) return;
      mountLive(file, file.type.startsWith('video/') ? null : await readAsDataUrl(file));
      applySettings(settings);
      if (controls.liveWallpaper) controls.liveWallpaper(); // обновить надпись «включены» в панели
    } catch { /* хранилище недоступно: живые обои просто не включатся */ }
  }

  // ---------- Эффекты: частицы и свет за курсором ----------

  let particleKey = '';
  let rafId = 0;
  let particleResize = null;

  function stopParticles() {
    cancelAnimationFrame(rafId);
    rafId = 0;
    if (particleResize) window.removeEventListener('resize', particleResize);
    particleResize = null;
    if (fx) fx.canvas.getContext('2d').clearRect(0, 0, fx.canvas.width, fx.canvas.height);
  }

  function startParticles(mode, accent) {
    const key = mode + accent;
    if (key === particleKey) return;
    particleKey = key;
    stopParticles();
    if (mode === 'off' || !fx) return;
    if (window.matchMedia('(prefers-reduced-motion: reduce)').matches) return;

    const canvas = fx.canvas;
    const ctx = canvas.getContext('2d');
    const resize = () => { canvas.width = window.innerWidth; canvas.height = window.innerHeight; };
    resize();
    particleResize = resize;
    window.addEventListener('resize', resize);
    const W = () => canvas.width;
    const H = () => canvas.height;
    const rnd = (a, b) => a + Math.random() * (b - a);
    let last = 0;

    // Каждый режим: init() создаёт частицы, frame(t) рисует один кадр.
    const modes = {
      snow: () => {
        const flakes = Array.from({ length: 110 }, () => ({ x: rnd(0, W()), y: rnd(0, H()), r: rnd(1, 3.2), v: rnd(0.4, 1.4), s: rnd(0, 6.28) }));
        return (t, step) => {
          ctx.clearRect(0, 0, W(), H());
          ctx.fillStyle = 'rgba(255,255,255,0.8)';
          for (const f of flakes) {
            f.y += f.v * step; f.x += Math.sin(t / 1200 + f.s) * 0.4 * step;
            if (f.y > H() + 5) { f.y = -5; f.x = rnd(0, W()); }
            ctx.beginPath(); ctx.arc(f.x, f.y, f.r, 0, 6.28); ctx.fill();
          }
        };
      },
      sakura: () => {
        const petals = Array.from({ length: 45 }, () => ({ x: rnd(0, W()), y: rnd(-H(), H()), r: rnd(5, 10), v: rnd(0.6, 1.5), a: rnd(0, 6.28), w: rnd(0.01, 0.03) }));
        return (t, step) => {
          ctx.clearRect(0, 0, W(), H());
          for (const p of petals) {
            p.y += p.v * step; p.x += Math.sin(t / 1500 + p.a) * 0.8 * step; p.a += p.w * step;
            if (p.y > H() + 15) { p.y = -15; p.x = rnd(0, W()); }
            ctx.save();
            ctx.translate(p.x, p.y); ctx.rotate(p.a);
            ctx.fillStyle = 'rgba(255,183,197,0.75)';
            ctx.beginPath(); ctx.ellipse(0, 0, p.r, p.r * 0.55, 0, 0, 6.28); ctx.fill();
            ctx.restore();
          }
        };
      },
      fireflies: () => {
        const flies = Array.from({ length: 40 }, () => ({ x: rnd(0, W()), y: rnd(0, H()), a: rnd(0, 6.28), s: rnd(0.2, 0.7), p: rnd(0, 6.28) }));
        return (t, step) => {
          ctx.clearRect(0, 0, W(), H());
          for (const f of flies) {
            f.a += rnd(-0.08, 0.08) * Math.sqrt(step);
            f.x += Math.cos(f.a) * f.s * step; f.y += Math.sin(f.a) * f.s * step;
            if (f.x < 0) f.x = W(); if (f.x > W()) f.x = 0; if (f.y < 0) f.y = H(); if (f.y > H()) f.y = 0;
            const glow = 0.35 + 0.35 * Math.sin(t / 700 + f.p);
            const grad = ctx.createRadialGradient(f.x, f.y, 0, f.x, f.y, 14);
            grad.addColorStop(0, accent); grad.addColorStop(1, 'transparent');
            ctx.globalAlpha = glow; ctx.fillStyle = grad;
            ctx.beginPath(); ctx.arc(f.x, f.y, 14, 0, 6.28); ctx.fill();
          }
          ctx.globalAlpha = 1;
        };
      },
      matrix: () => {
        const size = 16;
        const chars = 'アカサタナハマヤラワ0123456789ｱｲｳｴｵ';
        const drops = Array.from({ length: Math.ceil(W() / size) }, () => rnd(-50, 0));
        return () => {
          // Затухание шлейфа на прозрачном холсте: стираем часть прежнего кадра.
          ctx.globalCompositeOperation = 'destination-out';
          ctx.fillStyle = 'rgba(0,0,0,0.12)';
          ctx.fillRect(0, 0, W(), H());
          ctx.globalCompositeOperation = 'source-over';
          ctx.fillStyle = accent;
          ctx.font = size + 'px monospace';
          for (let i = 0; i < drops.length; i++) {
            ctx.globalAlpha = 0.55;
            ctx.fillText(chars[Math.floor(Math.random() * chars.length)], i * size, drops[i] * size);
            if (drops[i] * size > H() && Math.random() > 0.975) drops[i] = 0;
            drops[i] += 1;
          }
          ctx.globalAlpha = 1;
        };
      },
    };

    const draw = modes[mode]();
    const interval = mode === 'matrix' ? 55 : 0; // матрицу рисуем реже: ~18 кадров в секунду
    const loop = (t) => {
      rafId = requestAnimationFrame(loop);
      if (document.hidden) { last = 0; return; }
      if (t - last < interval) return;
      // Скорость движения не зависит от FPS; после долгой паузы частицы не скачут.
      const step = last ? Math.min(t - last, 100) / (1000 / 60) : 1;
      last = t;
      draw(t, step);
    };
    rafId = requestAnimationFrame(loop);
  }

  function syncEffects() {
    if (!fx || !settings) return;
    fx.cursor.style.display = settings.cursorLight ? 'block' : 'none';
    startParticles(settings.particles, settings.accent);
  }

  // ---------- «Убрать лишнее» ----------
  // Вкладки Nitro / Магазин / Задания / Запросы общения ищем в боковой колонке личных сообщений
  // по адресу ссылки (он не зависит от языка) или по названию (русскому и английскому).
  // Скрытое помечается атрибутом data-lss-hide, а правило display:none лежит в таблице стилей.
  const HIDE_ROWS = {
    hideNitro: { hrefs: ['/store'], names: ['nitro'] },
    hideShop: { hrefs: ['/shop'], names: ['магазин', 'shop'] },
    hideQuests: { hrefs: ['/quest-home', '/quests'], names: ['задания', 'quests'] },
    hideMessageRequests: { hrefs: ['/message-requests'], names: ['запросы общения', 'message requests'] },
  };
  const HIDE_SCAN_KEYS = [...Object.keys(HIDE_ROWS), 'hideQuestWidget', 'hideGiftButton'];
  let hideObserver = null;
  let hideTimer = 0;

  function scanHides() {
    document.querySelectorAll('[data-lss-hide]').forEach((n) => n.removeAttribute('data-lss-hide'));
    const rows = Object.entries(HIDE_ROWS).filter(([key]) => settings[key]);
    if (rows.length) {
      const nav = document.querySelector('nav[class*="privateChannels_"]');
      if (nav) {
        let seen = 0;
        for (const li of nav.querySelectorAll('li')) {
          if (++seen > 14) break; // служебные вкладки стоят в самом начале списка
          const a = li.querySelector('a[href]');
          const path = a ? new URL(a.href, location.href).pathname : '';
          const text = (li.textContent || '').trim().toLowerCase(); // читается только здесь, дальше не уходит
          // Название учитываем только у служебных вкладок (в их адресе нет номеров). Личная переписка
          // имеет номер канала в адресе, поэтому чат с человеком по имени «Nitro» или «Магазин» не скроется.
          const isService = !/\d{5,}/.test(path);
          for (const [, r] of rows) {
            const byHref = r.hrefs.some((h) => path === h || path.startsWith(h + '/'));
            const byName = isService && text.length > 0 && text.length < 30 && r.names.some((n) => text === n || text.startsWith(n));
            if (byHref || byName) li.setAttribute('data-lss-hide', '');
          }
        }
      }
    }
    if (settings.hideGiftButton) {
      // Кнопка подарка в поле ввода: имя класса у неё хешированное, поэтому ищем по подписи
      // (aria-label «Отправить подарок» / «Send a gift»). Скрываем весь «ярлык» кнопки, чтобы не
      // оставалось пустого места: поднимаемся, пока у предка нет других детей-соседей.
      for (const area of document.querySelectorAll('[class*="channelTextArea_"]')) {
        for (const btn of area.querySelectorAll('[aria-label]')) {
          if (!/подар|gift/i.test(btn.getAttribute('aria-label'))) continue;
          let node = btn;
          while (node.parentElement && node.parentElement !== area && node.parentElement.children.length === 1) node = node.parentElement;
          node.setAttribute('data-lss-hide', '');
        }
      }
    }
    if (settings.hideQuestWidget) {
      // Панель внизу слева состоит из блоков: карточка заданий, панель голоса и строка пользователя.
      // Скрываем блоки, в которых нет ни аватара пользователя, ни статуса голосового соединения.
      const panels = document.querySelector('section[class*="panels_"]');
      if (panels) {
        for (const child of panels.children) {
          const isAccount = child.querySelector('[class*="avatarWrapper_"]');
          const isVoice = child.querySelector('[class*="rtcConnection"]');
          if (!isAccount && !isVoice && child.offsetHeight > 0) child.setAttribute('data-lss-hide', '');
        }
      }
    }
  }

  // Следим за изменениями страницы, только пока включено хотя бы одно скрытие; проверки не чаще раза в 150 мс.
  function syncHides(s) {
    const any = HIDE_SCAN_KEYS.some((k) => s[k]);
    if (!any) {
      if (hideObserver) { hideObserver.disconnect(); hideObserver = null; }
      document.querySelectorAll('[data-lss-hide]').forEach((n) => n.removeAttribute('data-lss-hide'));
      return;
    }
    if (!hideObserver && document.body) {
      hideObserver = new MutationObserver(() => {
        if (!hideTimer) hideTimer = setTimeout(() => { hideTimer = 0; scanHides(); }, 150);
      });
      hideObserver.observe(document.body, { childList: true, subtree: true });
    }
    scanHides();
  }

  // ---------- Свой шрифт из файла ----------
  // Файл (.ttf/.otf/.woff/.woff2) лежит в IndexedDB страницы и подключается как шрифт «LssCustom».
  let fontFace = null;

  async function loadCustomFont() {
    try {
      const file = await idbGet('font');
      if (!file) return false;
      const face = new FontFace('LssCustom', await file.arrayBuffer());
      await face.load();
      if (fontFace) document.fonts.delete(fontFace);
      document.fonts.add(face);
      fontFace = face;
      return true;
    } catch {
      return false;
    }
  }

  async function setCustomFont(file) {
    if (!file) return 'нет файла';
    if (!/\.(ttf|otf|woff2?)$/i.test(file.name)) return 'нужен .ttf, .otf или .woff';
    if (file.size > 15 * 1024 * 1024) return 'файл больше 15 МБ';
    try {
      await new FontFace('LssCustom', await file.arrayBuffer()).load(); // проверка, что это настоящий шрифт
    } catch {
      return 'не удалось прочитать шрифт';
    }
    await idbPut('font', file);
    await loadCustomFont();
    setSetting('font', 'custom');
    refreshAll(); // обновить выпадающий список шрифта и подпись «загружен»
    return 'включён';
  }

  async function clearCustomFont() {
    await idbDel('font').catch(() => {});
    if (fontFace) { document.fonts.delete(fontFace); fontFace = null; }
    if (settings.font === 'custom') setSetting('font', 'discord');
    refreshAll();
  }

  // ---------- Своя тема для каждого сервера ----------
  // Если для сервера (или личных сообщений) включена своя тема, часть настроек (SERVER_KEYS)
  // берётся из неё, остальное общее. settings всегда содержит ИТОГОВЫЕ значения.
  const SERVER_KEYS = ['accent', 'bgStyle', 'tint', 'radius', 'glow', 'font', 'particles', 'liveGlow', 'cursorLight', 'borderAnim'];

  function currentScope() {
    const m = location.pathname.match(/^\/channels\/(@me|\d{5,25})(\/|$)/);
    if (!m) return null; // магазин, задания и т.п.: тема не привязана
    return m[1] === '@me' ? 'dm' : m[1];
  }
  const scopeTheme = () => (scope && globalSettings.serverThemes && globalSettings.serverThemes[scope]) || null;
  const effective = () => ({ ...globalSettings, ...(scopeTheme() || {}) });

  // Куда записать изменение: в тему текущего сервера (если она включена и настройка переопределяемая)
  // или в общие настройки. forceGlobal нужен расписанию: оно меняет именно общий стиль.
  function route(key, value, forceGlobal = false) {
    if (!forceGlobal && scopeTheme() && SERVER_KEYS.includes(key)) {
      const next = { ...scopeTheme(), [key]: value };
      globalSettings = { ...globalSettings, serverThemes: { ...globalSettings.serverThemes, [scope]: next } };
      send('serverTheme', { id: scope, patch: next });
    } else {
      globalSettings = { ...globalSettings, [key]: value };
      send('set', { patch: { [key]: value } });
    }
  }

  // Вызывается при каждой смене страницы: подставляет тему нового сервера.
  function onRoute() {
    if (!globalSettings) return;
    const next = currentScope();
    if (next === scope) return;
    scope = next;
    settings = effective();
    applySettings(settings);
    if (host) host.style.setProperty('--a', settings.accent);
    refreshAll();
  }

  // ---------- Расписание: день и ночь ----------
  // На границе «день/ночь» один раз применяется выбранный готовый стиль. Дальше ваши правки
  // не перезаписываются, пока не наступит следующая граница.
  const isDayNow = (s) => {
    const h = new Date().getHours();
    return s.dayStart <= s.nightStart ? (h >= s.dayStart && h < s.nightStart) : (h >= s.dayStart || h < s.nightStart);
  };

  function tickSchedule() {
    if (!globalSettings || !globalSettings.schedule || !host) return;
    const period = isDayNow(globalSettings) ? 'day' : 'night';
    if (period === globalSettings.scheduleLast) return;
    const name = period === 'day' ? globalSettings.dayPreset : globalSettings.nightPreset;
    const preset = PRESET_STYLES.find((p) => p.name === name);
    if (preset) applyPatch(preset.patch, true);
    route('scheduleLast', period, true);
  }

  // ---------- Плавные переходы между страницами ----------
  // Discord меняет страницы через history.pushState: оборачиваем его, при смене адреса
  // подставляем тему сервера и проигрываем короткое появление на главном блоке (<main>).
  let lastPath = location.pathname;
  function playTransition() {
    if (!settings || !settings.pageTransitions || location.pathname === lastPath) return;
    lastPath = location.pathname;
    setTimeout(() => {
      const main = document.querySelector('main');
      if (main && main.animate) {
        main.animate([{ opacity: 0, transform: 'translateY(8px)' }, { opacity: 1, transform: 'none' }], { duration: 260, easing: 'ease-out' });
      }
    }, 60);
  }
  const onNavigate = () => { onRoute(); playTransition(); };
  for (const method of ['pushState', 'replaceState']) {
    const original = history[method];
    history[method] = function (...args) {
      const result = original.apply(this, args);
      onNavigate();
      return result;
    };
  }
  window.addEventListener('popstate', onNavigate);

  // ---------- Панель настроек ----------

  const PRESETS = ['#00e08a', '#22d3ee', '#a78bfa', '#f472b6', '#fb923c', '#f87171', '#facc15', '#e5e7eb'];
  const CORNERS = [['tl', 'Верх слева'], ['tr', 'Верх справа'], ['bl', 'Низ слева'], ['br', 'Низ справа']];
  const BG_OPTIONS = [['flat', 'Плоский'], ['glow', 'Свечение'], ['aurora', 'Аврора'], ['grid', 'Сетка']];
  const FONT_OPTIONS = [['discord', 'Как в Discord'], ['segoe', 'Segoe UI'], ['trebuchet', 'Trebuchet MS'], ['georgia', 'Georgia (с засечками)'], ['consolas', 'Consolas (моно)'], ['custom', 'Свой (из файла)']];
  const AVATAR_SHAPES = [['default', 'Как у Discord'], ['round', 'Круг'], ['squircle', 'Скруглённый квадрат'], ['square', 'Квадрат']];
  const AVATAR_FRAMES = [['original', 'Как у Discord (ваша рамка)'], ['none', 'Без рамки (вырезать родную)'], ['ring', 'Кольцо'], ['glow', 'Неоновое свечение'], ['double', 'Двойное кольцо'], ['dashed', 'Пунктир'], ['rainbow', 'Переливающаяся'],
    ['spin', 'Вращающееся сияние'], ['sparks', 'Искры по кругу'], ['flame', 'Пламя'], ['halo', 'Пульсирующее гало']];
  const MESSAGE_STYLES = [['default', 'Как у Discord'], ['bubbles', 'Пузыри'], ['cards', 'Карточки']];
  const SPEAKING_STYLES = [['original', 'Как у Discord (зелёная)'], ['ring', 'Кольцо акцента'], ['pulse', 'Пульсирующее'], ['neon', 'Неон']];
  const ICON_OPTIONS = [['default', 'Обычный Discord'], ['pumpkin', 'Хэллоуин: тыква'], ['ghost', 'Хэллоуин: привидение'], ['bat', 'Хэллоуин: летучие мыши'], ['witch', 'Хэллоуин: шляпа ведьмы'],
    ['web', 'Хэллоуин: паутина с пауком'], ['skull', 'Хэллоуин: череп'], ['moon', 'Ночь: луна и звёзды'], ['santa', 'Зима: шапка Деда Мороза'], ['sakura', 'Весна: сакура'], ['neon', 'Неоновое кольцо']];
  const HOUR_OPTIONS =Array.from({ length: 24 }, (_, h) => [h, String(h).padStart(2, '0') + ':00']);
  const PARTICLE_OPTIONS = [['off', 'Выключены'], ['snow', 'Снег'], ['sakura', 'Лепестки сакуры'], ['fireflies', 'Светлячки'], ['matrix', 'Матрица']];

  // Стили панели: adoptedStyleSheets вместо <style>, чтобы не зависеть от CSP страницы.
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
    :host([data-fab="0"]) .fab { display: none; }
    .fab:hover, .fab.open { opacity: 1; box-shadow: 0 0 18px color-mix(in srgb, var(--a) 45%, transparent); }
    .fab.open { transform: rotate(60deg); }
    .panel { position: absolute; width: 300px; padding: 14px; border-radius: 14px;
      background: rgba(8,8,8,.93); backdrop-filter: blur(16px); border: 1px solid color-mix(in srgb, var(--a) 28%, transparent);
      box-shadow: 0 16px 48px rgba(0,0,0,.65); display: none; max-height: calc(100vh - 80px); overflow-y: auto; }
    .panel.open { display: block; }
    :host([data-corner="br"]) .panel { right: 0; bottom: 48px; }
    :host([data-corner="bl"]) .panel { left: 0; bottom: 48px; }
    :host([data-corner="tr"]) .panel { right: 0; top: 48px; }
    :host([data-corner="tl"]) .panel { left: 0; top: 48px; }
    h3 { margin: 0 0 10px; font-size: 14px; color: var(--a); letter-spacing: .02em; }
    h4 { margin: 14px 0 8px; font-size: 12px; color: var(--a); letter-spacing: .03em; text-transform: uppercase; }
    h4:first-child { margin-top: 0; }
    .tabs { display: flex; flex-wrap: wrap; gap: 4px; margin-bottom: 12px; }
    .tab { flex: 1 0 22%; padding: 6px 2px; border-radius: 8px; border: 1px solid #2a2a2a; background: #111; color: #9bb5a7; font-size: 12px; cursor: pointer; }
    .tab:hover { color: #fff; }
    .tab.on { color: #fff; border-color: var(--a); box-shadow: 0 0 10px color-mix(in srgb, var(--a) 30%, transparent); }
    .credits { margin: 0 0 18px; color: #9bb5a7; font-size: 11px; letter-spacing: .03em; }
    .credits span { color: var(--a); }
    .author-mark { position: fixed !important; top: 8px !important; right: 124px !important; pointer-events: none !important;
      display: inline-flex !important; visibility: visible !important; opacity: 1 !important; z-index: 2147483647 !important;
      align-items: center; gap: 7px; padding: 3px 11px; border-radius: 9px;
      background: rgba(10, 13, 18, 0.72); border: 1px solid color-mix(in srgb, var(--a) 62%, transparent);
      color: #f6f8ff; font-size: 11px; font-weight: 700; letter-spacing: .04em; line-height: 1.25;
      box-shadow: 0 2px 10px rgba(0, 0, 0, .48), 0 0 10px color-mix(in srgb, var(--a) 22%, transparent);
      backdrop-filter: blur(8px); white-space: nowrap; }
    .author-mark::before { content: ''; width: 6px; height: 6px; border-radius: 50%; flex-shrink: 0;
      background: var(--a); box-shadow: 0 0 8px var(--a); }
    .sect { display: none; }
    .sect.on { display: block; }
    .presets { display: grid; grid-template-columns: repeat(3, 1fr); gap: 6px; }
    .pre { padding: 7px 2px; border-radius: 8px; border: 1px solid #2a2a2a; background: #111; color: #e8f5ee; font-size: 12px; cursor: pointer; border-bottom: 3px solid var(--c); }
    .pre:hover { background: #181818; }
    /* «Живое свечение»: два больших мягких пятна акцентного цвета медленно дрейфуют по окну.
       Анимируется только transform (считает видеокарта). */
    .fx { position: fixed; inset: 0; pointer-events: none; overflow: hidden; display: none; }
    :host([data-fx="1"]) .fx { display: block; }
    .fx i { position: absolute; width: 70vmax; height: 70vmax; border-radius: 50%; opacity: 0.14; will-change: transform;
      background: radial-gradient(circle, var(--a), transparent 65%); }
    .fx i:nth-child(1) { left: -20vmax; top: -25vmax; animation: drift1 38s ease-in-out infinite alternate; }
    .fx i:nth-child(2) { right: -25vmax; bottom: -30vmax; animation: drift2 46s ease-in-out infinite alternate;
      background: radial-gradient(circle, color-mix(in srgb, var(--a) 55%, #7c3aed), transparent 65%); }
    @keyframes drift1 { to { transform: translate(35vmax, 25vmax) scale(1.2); } }
    @keyframes drift2 { to { transform: translate(-30vmax, -20vmax) scale(0.9); } }
    @media (prefers-reduced-motion: reduce) { .fx i { animation: none; } }
    canvas.particles { position: fixed; inset: 0; pointer-events: none; }
    .cursor { position: fixed; left: 0; top: 0; width: 460px; height: 460px; margin: -230px 0 0 -230px; border-radius: 50%;
      pointer-events: none; display: none; will-change: transform;
      background: radial-gradient(circle, color-mix(in srgb, var(--a) 16%, transparent), transparent 65%); }
    .row { margin-bottom: 12px; }
    .row > label, .row > .lbl { display: flex; justify-content: space-between; margin-bottom: 5px; color: #9bb5a7; font-size: 12px; }
    .hint { margin-top: 4px; color: #6d8578; font-size: 11px; }
    .swatches { display: flex; gap: 6px; flex-wrap: wrap; align-items: center; }
    .sw { width: 22px; height: 22px; border-radius: 50%; border: 2px solid transparent; cursor: pointer; padding: 0; }
    .sw.on { border-color: #fff; }
    input[type=color] { width: 26px; height: 22px; padding: 0; border: 1px solid #333; border-radius: 6px; background: none; cursor: pointer; }
    input[type=range] { width: 100%; accent-color: var(--a); }
    select { width: 100%; background: #111; color: #e8f5ee; border: 1px solid #2a2a2a; border-radius: 8px; padding: 5px 7px; }
    .toggle { display: flex; justify-content: space-between; align-items: center; color: #9bb5a7; font-size: 12px; }
    input[type=text] { width: 100%; background: #111; color: #e8f5ee; border: 1px solid #2a2a2a; border-radius: 8px; padding: 6px 8px; margin-bottom: 6px; }
    input[type=text]:focus { outline: none; border-color: var(--a); }
    .setrow { display: flex; align-items: center; gap: 6px; margin: 4px 0; }
    .setrow span { flex: 1; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
    .setrow button { flex: none; padding: 4px 8px; border-radius: 6px; border: 1px solid #2a2a2a; background: #111; color: #cfe5d9; cursor: pointer; font-size: 12px; }
    .setrow button:hover { border-color: var(--a); color: #fff; }
    .btns { display: flex; gap: 6px; }
    button.btn { flex: 1; padding: 6px; border-radius: 8px; border: 1px solid #2a2a2a; background: #111; color: #cfe5d9; cursor: pointer; font-size: 12px; }
    button.btn:hover { border-color: var(--a); color: #fff; }
    button.reset { width: 100%; margin-top: 2px; padding: 7px; border-radius: 8px; border: 1px solid #2a2a2a; background: #111; color: #9bb5a7; cursor: pointer; }
    button.reset:hover { color: #fff; border-color: var(--a); }
    .plug { border: 1px solid #243329; border-radius: 10px; padding: 9px 10px; margin-bottom: 10px; background: rgba(255,255,255,.02); }
    .plug .nm { color: #e8f5ee; font-size: 13px; }
    .plug .nm small { color: #6d8578; margin-left: 6px; }
    .plug .st { margin-top: 4px; font-size: 11px; color: #6d8578; }
    .plug .st.ok { color: #5fd38d; } .plug .st.bad { color: #ff8a80; } .plug .st.warn { color: #ffcc66; }
    .plug .opts { margin-top: 8px; padding-top: 8px; border-top: 1px solid #1d2a22; }
    .plug button.btn { margin-top: 6px; }
  `;

  // Мини-хелпер создания элементов (без innerHTML: не зависим от Trusted Types).
  function el(tag, props = {}, ...children) {
    const node = document.createElement(tag);
    for (const [k, v] of Object.entries(props)) {
      if (k === 'class') node.className = v;
      else if (k === 'text') node.textContent = v;
      else node.setAttribute(k, v);
    }
    node.append(...children);
    return node;
  }

  const refreshAll = () => Object.values(controls).forEach((update) => update());

  // Одна настройка: применяем сразу, сохраняет лаунчер (он проверяет значения).
  function setSetting(key, value) {
    route(key, value);
    settings = effective();
    // Текст и иконки статуса не меняют оформление Discord.
    if (key.startsWith('splash')) return;
    applySettings(settings);
    host.style.setProperty('--a', settings.accent); // --a: акцент самой панели
  }

  // Сразу несколько настроек (готовые стили, расписание).
  function applyPatch(patch, forceGlobal = false) {
    for (const [key, value] of Object.entries(patch)) route(key, value, forceGlobal);
    settings = effective();
    applySettings(settings);
    host.style.setProperty('--a', settings.accent);
    refreshAll();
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
    const refresh = controls.accent;
    picker.addEventListener('input', refresh);
    swatches.forEach((b) => b.addEventListener('click', refresh));
    return el('div', { class: 'row' }, el('div', { class: 'lbl' }, el('span', { text: 'Акцентный цвет' })), wrap);
  }

  function splashColorRow() {
    const picker = el('input', { type: 'color', value: settings.splashColor, title: 'Цвет заставки' });
    picker.addEventListener('input', () => setSetting('splashColor', picker.value));
    controls.splashColor = () => { picker.value = settings.splashColor; };
    return el('div', { class: 'row' }, el('div', { class: 'lbl' }, el('span', { text: 'Цвет заставки' })), picker);
  }

  // Переключатель (галочка) для логической настройки.
  function toggleRow(key, label, hint) {
    const box = el('input', { type: 'checkbox' });
    box.checked = settings[key];
    box.addEventListener('change', () => setSetting(key, box.checked));
    controls[key] = () => { box.checked = settings[key]; };
    const row = el('div', { class: 'row' }, el('div', { class: 'toggle' }, el('span', { text: label }), box));
    if (hint) row.append(el('div', { class: 'hint', text: hint }));
    return row;
  }

  // Универсальный выпадающий список: options: массив пар [значение, подпись].
  function selectRow(key, label, options, asNumber = false) {
    const select = el('select', {}, ...options.map(([v, t]) => el('option', { value: v, text: t })));
    select.value = settings[key];
    select.addEventListener('change', () => setSetting(key, asNumber ? Number(select.value) : select.value));
    controls[key] = () => { select.value = settings[key]; };
    return el('div', { class: 'row' }, el('div', { class: 'lbl' }, el('span', { text: label })), select);
  }

  // Текстовое поле ввода для строковой настройки.
  function textRow(key, label, hint, placeholder = '', maxLength = 128) {
    const input = el('input', { type: 'text', placeholder, value: settings[key] != null ? settings[key] : '', maxlength: String(maxLength) });

    // Предотвращаем перехват клавиатурных событий (Backspace, Delete, Ctrl+A, стрелки) глобальными обработчиками Discord
    const stopKeys = (e) => e.stopPropagation();
    input.addEventListener('keydown', stopKeys);
    input.addEventListener('keyup', stopKeys);
    input.addEventListener('keypress', stopKeys);

    let debounceTimer = null;
    const commit = (immediate = false) => {
      clearTimeout(debounceTimer);
      setSetting(key, input.value);
    };

    input.addEventListener('input', () => {
      clearTimeout(debounceTimer);
      debounceTimer = setTimeout(() => {
        setSetting(key, input.value);
      }, 200);
    });
    input.addEventListener('change', () => commit(true));
    input.addEventListener('blur', () => commit(true));

    // Не перезаписывать значение из внешних обновлений, пока пользователь держит фокус в этом поле
    controls[key] = () => {
      if (input.matches(':focus') || document.activeElement === input) return;
      input.value = settings[key] != null ? settings[key] : '';
    };

    const clearBtn = el('button', { type: 'button', text: '✕', title: 'Очистить поле' });
    clearBtn.style.padding = '0 10px';
    clearBtn.style.height = '32px';
    clearBtn.style.border = '1px solid #2a2a2a';
    clearBtn.style.background = '#181818';
    clearBtn.style.color = '#9bb5a7';
    clearBtn.style.borderRadius = '8px';
    clearBtn.style.cursor = 'pointer';
    clearBtn.style.flexShrink = '0';
    clearBtn.style.fontSize = '12px';
    clearBtn.addEventListener('click', (e) => {
      e.preventDefault();
      e.stopPropagation();
      input.value = '';
      commit(true);
      input.focus();
    });

    const inputWrap = el('div', { style: 'display:flex; gap:6px; align-items:center; margin-bottom:4px;' }, input, clearBtn);
    input.style.marginBottom = '0';
    input.style.flex = '1';

    const row = el('div', { class: 'row' },
      el('div', { class: 'lbl' }, el('span', { text: label })),
      inputWrap
    );
    if (hint) row.append(el('div', { class: 'hint', text: hint }));
    return row;
  }

  // Вкладка «Плагины»: список из папки plugins/, включение, статус и настройки, описанные в plugin.json.
  // Список приходит от лаунчера (window.__lssPlugins.onList), состояние запуска берём из рантайма.
  function pluginsSection() {
    const box = el('div', {});
    const P = window.__lssPlugins;

    // Поле для одной настройки плагина по её описанию из манифеста.
    function settingRow(p, def) {
      const cur = p.values[def.key];
      const set = (v) => P.setValue(p.id, def.key, v);
      let input;
      if (def.type === 'toggle') {
        input = el('input', { type: 'checkbox' }); input.checked = !!cur;
        input.addEventListener('change', () => set(input.checked));
        return el('div', { class: 'row' }, el('div', { class: 'toggle' }, el('span', { text: def.label }), input), def.hint ? el('div', { class: 'hint', text: def.hint }) : '');
      }
      if (def.type === 'select') {
        input = el('select', {}, ...def.options.map(([v, t]) => el('option', { value: v, text: t })));
        input.value = cur;
        input.addEventListener('change', () => set(input.value));
      } else if (def.type === 'number') {
        const val = el('span', { text: String(cur) });
        input = el('input', { type: 'range', min: def.min, max: def.max, step: def.step, value: cur });
        input.addEventListener('input', () => { val.textContent = input.value; set(Number(input.value)); });
        return el('div', { class: 'row' }, el('div', { class: 'lbl' }, el('span', { text: def.label }), val), input, def.hint ? el('div', { class: 'hint', text: def.hint }) : '');
      } else {
        input = el('input', { type: 'text', maxlength: def.maxLength, value: cur });
        input.addEventListener('change', () => set(input.value));
      }
      return el('div', { class: 'row' }, el('div', { class: 'lbl' }, el('span', { text: def.label })), input, def.hint ? el('div', { class: 'hint', text: def.hint }) : '');
    }

    function card(p) {
      const rt = P.runtime(p.id);
      const on = p.status === 'on' || p.status === 'changed';
      const check = el('input', { type: 'checkbox' });
      check.checked = on;
      check.disabled = p.status === 'invalid';
      check.addEventListener('change', () => send('plugin:enable', { id: p.id, enabled: check.checked }));
      const c = el('div', { class: 'plug' },
        el('div', { class: 'toggle' }, el('span', { class: 'nm', text: p.name }, el('small', { text: (p.version ? 'v' + p.version : '') + (p.author ? ' · ' + p.author : '') })), check));
      if (p.description) c.append(el('div', { class: 'hint', text: p.description }));
      const st = (cls, text) => c.append(el('div', { class: 'st ' + cls, text }));
      if (p.status === 'invalid') st('bad', 'Ошибка: ' + p.error);
      else if (p.status === 'off') st('', rt.stopped ? 'Остановлен: ' + rt.stopped : 'Выключен');
      else if (p.status === 'changed') {
        st('warn', 'Файлы изменены после включения, поэтому плагин не запущен. Проверьте код и нажмите «Принять и запустить».');
        const b = el('button', { class: 'btn', text: 'Принять и запустить' });
        b.addEventListener('click', () => send('plugin:reload', { id: p.id }));
        c.append(b);
      } else {
        if (rt.stopped) st('bad', 'Остановлен: ' + rt.stopped);
        else if (rt.error) st('bad', 'Работает, но была ошибка: ' + rt.error);
        else st('ok', rt.running ? 'Работает' : 'Запускается…');
        const b = el('button', { class: 'btn', text: 'Перезапустить' });
        b.addEventListener('click', () => send('plugin:reload', { id: p.id }));
        if (p.settings.length) c.append(el('div', { class: 'opts' }, ...p.settings.map((d) => settingRow(p, d))));
        c.append(b);
      }
      return c;
    }

    const refresh = (list) => {
      box.replaceChildren(
        el('div', { class: 'hint', text: 'Плагин — это код, который работает прямо в окне Discord и видит всё, что видит страница, в том числе данные аккаунта. Включайте только плагины, которые написали сами или прочитали целиком. Плагин не запустится сам, если его файлы изменились после включения.' }),
        ...(list.length ? list.map(card) : [el('div', { class: 'hint', text: 'Плагинов нет. Положите папку плагина в plugins/ (пример: plugins/hello).' })]));
      const open = el('button', { class: 'btn', text: 'Открыть папку plugins' });
      open.addEventListener('click', () => send('plugin:openDir'));
      const reload = el('button', { class: 'btn', text: 'Обновить список' });
      reload.addEventListener('click', () => send('plugin:list'));
      box.append(el('div', { class: 'btns' }, open, reload));
    };
    if (P) P.onList(refresh); else box.append(el('div', { class: 'hint', text: 'Рантайм плагинов не загружен.' }));
    return box;
  }

  // Автозапуск вместе с Windows: галочка, состояние присылает лаунчер (он проверяет ярлык в папке автозагрузки).
  let autostart = false;
  function autostartRow() {
    const box = el('input', { type: 'checkbox' });
    const note = el('div', { class: 'hint', text: 'Лаунчер запускается скрыто вместе с Windows и открывает Discord со всеми настройками. Нужно, чтобы свой автозапуск у Discord был выключен (Настройки Discord → Настройки Windows → «Открывать Discord»).' });
    box.checked = autostart;
    box.addEventListener('change', () => send('autostart', { enabled: box.checked }));
    controls.autostart = () => { box.checked = autostart; };
    return el('div', { class: 'row' }, el('div', { class: 'toggle' }, el('span', { text: 'Запускать вместе с Windows' }), box), note);
  }

  // Свой шрифт из файла: выбор, статус и кнопка «Убрать».
  function fontFileRow() {
    const status = el('span', { text: '' });
    const input = el('input', { type: 'file', accept: '.ttf,.otf,.woff,.woff2', style: 'display:none' });
    const pick = el('button', { class: 'btn', text: 'Файл шрифта…' });
    const clear = el('button', { class: 'btn', text: 'Убрать' });
    const refresh = () => { status.textContent = fontFace ? 'загружен' : 'нет'; };
    pick.addEventListener('click', () => input.click());
    input.addEventListener('change', async () => {
      try { status.textContent = await setCustomFont(input.files[0]); } catch { status.textContent = 'не удалось'; }
      input.value = '';
    });
    clear.addEventListener('click', async () => { await clearCustomFont(); refresh(); });
    controls.fontFile = refresh;
    refresh();
    return el('div', { class: 'row' }, el('div', { class: 'lbl' }, el('span', { text: 'Свой шрифт (.ttf, .otf, .woff)' }), status), el('div', { class: 'btns' }, pick, clear, input));
  }

  // Строка «Своя тема для этого сервера» (вкладка «Авто»).
  function serverThemeRow() {
    const note = el('div', { class: 'hint', text: '' });
    const box = el('input', { type: 'checkbox' });
    const refresh = () => {
      box.disabled = !scope;
      box.checked = !!scopeTheme();
      note.textContent = !scope ? 'Откройте сервер или личные сообщения: тема привязывается к ним.'
        : scope === 'dm' ? 'Сейчас открыты: личные сообщения.'
          : 'Сейчас открыт: ' + document.title.replace(/^\(\d+\)\s*/, '').slice(0, 40);
    };
    box.addEventListener('change', () => {
      if (!scope) return;
      if (box.checked) {
        // Снимок текущих значений: дальше правки на вкладках пойдут только в тему этого сервера.
        const snapshot = {};
        for (const k of SERVER_KEYS) snapshot[k] = settings[k];
        globalSettings = { ...globalSettings, serverThemes: { ...globalSettings.serverThemes, [scope]: snapshot } };
        send('serverTheme', { id: scope, patch: snapshot });
      } else {
        const rest = { ...globalSettings.serverThemes };
        delete rest[scope];
        globalSettings = { ...globalSettings, serverThemes: rest };
        send('serverTheme', { id: scope, patch: null });
      }
      settings = effective();
      applySettings(settings);
      host.style.setProperty('--a', settings.accent);
      refreshAll();
    });
    controls.serverTheme = refresh;
    refresh();
    return el('div', { class: 'row' }, el('div', { class: 'toggle' }, el('span', { text: 'Своя тема для этого сервера' }), box), note);
  }

  // ----- Наборы настроек: сохранить текущий вид, применить, удалить, экспорт и импорт файлом -----
  let setsStatus = null; // строка состояния («Набор сохранён», путь файла экспорта…)

  function setsRows() {
    const nameInput = el('input', { type: 'text', placeholder: 'Название набора', maxlength: '24' });
    const saveBtn = el('button', { class: 'btn', text: 'Сохранить текущие настройки', style: 'width:100%;flex:none;margin-bottom:8px' });
    const list = el('div', {});
    const status = el('div', { class: 'hint', text: '' });
    setsStatus = status;

    const render = () => {
      list.replaceChildren();
      const names = Object.keys((globalSettings && globalSettings.profiles) || {});
      if (!names.length) list.append(el('div', { class: 'hint', text: 'Сохранённых наборов пока нет.' }));
      for (const name of names) {
        const apply = el('button', { text: 'Применить' });
        const del = el('button', { text: '✕', title: 'Удалить набор' });
        apply.addEventListener('click', () => send('profile:load', { name }));
        del.addEventListener('click', () => send('profile:delete', { name }));
        list.append(el('div', { class: 'setrow' }, el('span', { text: name }), apply, del));
      }
    };
    controls.profiles = render;
    render();

    const save = () => { send('profile:save', { name: nameInput.value }); nameInput.value = ''; };
    saveBtn.addEventListener('click', save);
    nameInput.addEventListener('keydown', (e) => { if (e.key === 'Enter') save(); });

    const exportBtn = el('button', { class: 'btn', text: 'Экспорт в файл' });
    const importBtn = el('button', { class: 'btn', text: 'Импорт из файла…' });
    const fileInput = el('input', { type: 'file', accept: '.json,application/json', style: 'display:none' });
    exportBtn.addEventListener('click', () => send('export'));
    importBtn.addEventListener('click', () => fileInput.click());
    fileInput.addEventListener('change', async () => {
      try {
        const file = fileInput.files[0];
        if (!file || file.size > 300 * 1024) { status.textContent = 'Файл слишком большой или не выбран'; return; }
        const data = JSON.parse(await file.text());
        send('import', { settings: data.settings || data });
      } catch { status.textContent = 'Не удалось прочитать файл (нужен .json)'; }
      fileInput.value = '';
    });

    return [
      el('h4', { text: 'Наборы настроек' }),
      el('div', { class: 'hint', text: 'Набор запоминает внешний вид (цвета, фон, эффекты, аватарки, скрытие лишнего). Картинки, живые обои и шрифт из файла в набор не входят.', style: 'margin-bottom:8px' }),
      nameInput, saveBtn, list,
      el('div', { class: 'btns', style: 'margin-top:8px' }, exportBtn, importBtn, fileInput),
      status,
    ];
  }

  // Расписание: включение сразу применяет стиль текущего периода.
  function scheduleToggleRow() {
    const box = el('input', { type: 'checkbox' });
    box.checked = settings.schedule;
    box.addEventListener('change', () => {
      route('schedule', box.checked, true);
      route('scheduleLast', '', true); // забыть прошлый период, чтобы стиль применился сразу
      tickSchedule();
    });
    controls.schedule = () => { box.checked = settings.schedule; };
    return el('div', { class: 'row' }, el('div', { class: 'toggle' }, el('span', { text: 'Менять стиль по времени' }), box));
  }

  function presetsRow() {
    const grid = el('div', { class: 'presets' });
    for (const p of PRESET_STYLES) {
      const b = el('button', { class: 'pre', text: p.name, style: `--c:${p.patch.accent}` });
      b.addEventListener('click', () => applyPatch(p.patch));
      grid.append(b);
    }
    return el('div', { class: 'row' }, el('div', { class: 'lbl' }, el('span', { text: 'Готовые стили (в один клик)' })), grid);
  }

  // Статичная картинка на фон: файл читается здесь, уменьшается до 1920 px и сжимается в JPEG
  // (так в памяти и в CSS она занимает мало места), затем отправляется лаунчеру на сохранение.
  async function loadWallpaperFile(file) {
    if (!file || file.size > 40 * 1024 * 1024) return null;
    const bitmap = await createImageBitmap(file);
    const scale = Math.min(1, 1920 / bitmap.width);
    const canvas = document.createElement('canvas');
    canvas.width = Math.round(bitmap.width * scale);
    canvas.height = Math.round(bitmap.height * scale);
    canvas.getContext('2d').drawImage(bitmap, 0, 0, canvas.width, canvas.height);
    bitmap.close();
    return canvas.toDataURL('image/jpeg', 0.88);
  }

  async function autoAccentNow(statusEl) {
    try {
      const hex = await accentFromCurrentMedia();
      if (!hex) { if (statusEl) statusEl.textContent = 'сначала выберите картинку'; return; }
      setSetting('accent', hex);
      controls.accent();
      if (statusEl) statusEl.textContent = hex;
    } catch { if (statusEl) statusEl.textContent = 'не удалось'; }
  }

  function wallpaperRows() {
    // --- статичная картинка ---
    const status = el('span', { text: '' });
    const refresh = () => { status.textContent = settings.wallpaper && wallpaperData ? 'включена' : 'нет'; };
    const fileInput = el('input', { type: 'file', accept: 'image/png,image/jpeg,image/bmp,image/webp', style: 'display:none' });
    const pick = el('button', { class: 'btn', text: 'Выбрать картинку…' });
    const clear = el('button', { class: 'btn', text: 'Убрать' });
    pick.addEventListener('click', () => fileInput.click());
    fileInput.addEventListener('change', async () => {
      try {
        const data = await loadWallpaperFile(fileInput.files[0]);
        if (!data) return;
        wallpaperData = data;
        globalSettings = { ...globalSettings, wallpaper: true };
        settings = effective();
        send('wallpaper:set', { data });
        applySettings(settings);
        refresh();
        if (settings.autoAccent) autoAccentNow();
      } catch { status.textContent = 'не удалось прочитать'; }
      fileInput.value = '';
    });
    clear.addEventListener('click', () => {
      wallpaperData = null;
      globalSettings = { ...globalSettings, wallpaper: false };
      settings = effective();
      send('wallpaper:clear');
      applySettings(settings);
      refresh();
    });
    controls.wallpaper = refresh;
    refresh();
    const staticRow = el('div', { class: 'row' }, el('div', { class: 'lbl' }, el('span', { text: 'Картинка на фон' }), status), el('div', { class: 'btns' }, pick, clear, fileInput));

    // --- живые обои ---
    const liveStatus = el('span', { text: '' });
    const liveRefresh = () => { liveStatus.textContent = settings.liveWallpaper && liveUrl ? 'включены' : 'нет'; };
    const liveInput = el('input', { type: 'file', accept: 'video/webm,image/gif', style: 'display:none' });
    const livePick = el('button', { class: 'btn', text: 'Видео .webm / GIF…' });
    const liveClear = el('button', { class: 'btn', text: 'Убрать' });
    livePick.addEventListener('click', () => liveInput.click());
    liveInput.addEventListener('change', async () => {
      try { liveStatus.textContent = await setLive(liveInput.files[0]); } catch { liveStatus.textContent = 'не удалось'; }
      liveInput.value = '';
    });
    liveClear.addEventListener('click', async () => { await clearLive(); liveRefresh(); });
    controls.liveWallpaper = liveRefresh;
    liveRefresh();
    const liveRow = el('div', { class: 'row' },
      el('div', { class: 'lbl' }, el('span', { text: 'Живые обои' }), liveStatus),
      el('div', { class: 'btns' }, livePick, liveClear, liveInput),
      el('div', { class: 'hint', text: 'Видео крутится по кругу без звука. Нагружает видеокарту и память, при желании отключается кнопкой «Убрать». В Discord играет формат .webm.' }));

    // --- цвет из картинки ---
    const accStatus = el('span', { text: '', style: 'margin-left:8px;color:#9bb5a7;font-size:12px' });
    const accBtn = el('button', { class: 'btn', text: 'Цвет из картинки', style: 'flex:none;padding:6px 10px' });
    accBtn.addEventListener('click', () => autoAccentNow(accStatus));
    const accRow = el('div', { class: 'row' }, accBtn, accStatus);
    return [staticRow, liveRow, accRow, toggleRow('autoAccent', 'Цвет из картинки автоматически')];
  }

  // Диагностика: что лежит под основными областями окна (только классы и цвета, без текста).
  function runDiagnostics(statusEl) {
    const describe = (e) => {
      const cs = getComputedStyle(e);
      const cls = (typeof e.className === 'string' ? e.className : '').split(/\s+/).filter(Boolean).slice(0, 3).join('.');
      return '  ' + e.tagName.toLowerCase() + (cls ? '.' + cls : '') + '  bg=' + cs.backgroundColor
        + '  img=' + cs.backgroundImage.slice(0, 70) + '  base-low=' + cs.getPropertyValue('--background-base-low').trim().slice(0, 60);
    };
    const w = window.innerWidth;
    const h = window.innerHeight;
    // Точки по основным областям и по линии заголовка (полоса «Друзья / название канала»).
    const points = [['сервера', 36, h / 2], ['каналы', 150, h / 2], ['чат', w / 2, h * 0.45], ['участники', w - 100, h / 2],
      ['заголовок, середина', w / 2, 96], ['заголовок, слева', 430, 96], ['заголовок, справа', w - 360, 96]];
    const root = getComputedStyle(document.documentElement);
    const lines = [
      'html: ' + document.documentElement.className,
      'таблиц стилей: ' + document.styleSheets.length,
      'крючок chat: ' + root.getPropertyValue('--background-gradient-chat').trim().slice(0, 120),
      'крючок lower (заголовок): ' + root.getPropertyValue('--background-gradient-lower').trim().slice(0, 120),
      'base-low на html: ' + root.getPropertyValue('--background-base-low').trim(),
      'app-frame-background: ' + root.getPropertyValue('--app-frame-background').trim(),
      '',
    ];
    // Для «Убрать лишнее»: служебные строки боковой колонки (адреса без ID; текст только у вкладок
    // без номеров в адресе, то есть не у личных переписок) и блоки панели пользователя.
    const nav = document.querySelector('nav[class*="privateChannels_"]');
    lines.push('== строки боковой колонки личных сообщений:');
    if (nav) {
      [...nav.querySelectorAll('li')].slice(0, 14).forEach((li) => {
        const a = li.querySelector('a[href]');
        const p = a ? new URL(a.href, location.href).pathname.replace(/\d{5,}/g, ':id') : '-';
        const label = p.includes(':id') ? '' : (li.textContent || '').trim().slice(0, 30);
        lines.push('  ' + p + (label ? '  «' + label + '»' : '') + '  скрыто=' + li.hasAttribute('data-lss-hide'));
      });
    } else lines.push('  (колонка не найдена)');
    // Кнопки поля ввода (для «Кнопка подарка»): подпись кнопки и классы, без текста сообщений.
    lines.push('== кнопки поля ввода сообщения:');
    const area = document.querySelector('[class*="channelTextArea_"]');
    if (area) {
      [...area.querySelectorAll('button, [role="button"]')].slice(0, 12).forEach((b) => lines.push('  '
        + b.tagName.toLowerCase() + '.' + String(b.className).split(/\s+/).slice(0, 2).join('.')
        + '  подпись=«' + (b.getAttribute('aria-label') || '') + '»  скрыто=' + (b.closest('[data-lss-hide]') ? 'да' : 'нет')));
    } else lines.push('  (поле ввода не найдено)');
    // Для рамок и формы аватарок: цепочка элементов вокруг первых аватарок (классы, без имён и текста).
    lines.push('== аватарки (элемент < родитель < ещё выше):');
    const cn = (n) => String((n.className && n.className.baseVal !== undefined ? n.className.baseVal : n.className) || '').split(/\s+/).filter(Boolean).slice(0, 2).join('.');
    for (const a of [...document.querySelectorAll('svg:has(> foreignObject[mask]), img[class*="avatar_"]')].slice(0, 5)) {
      const chain = [];
      for (let n = a, i = 0; n && i < 3; n = n.parentElement, i++) chain.push(n.tagName.toLowerCase() + (cn(n) ? '.' + cn(n) : ''));
      const cs = getComputedStyle(a);
      // кто обрезает свечение: overflow/clip-path/contain у цепочки предков (до 6 уровней)
      const clip = [];
      for (let n = a, i = 0; n && i < 6; n = n.parentElement, i++) {
        const c = getComputedStyle(n);
        if (c.overflow !== 'visible' || c.clipPath !== 'none' || c.contain !== 'none') clip.push(n.tagName.toLowerCase() + (cn(n) ? '.' + cn(n) : '') + ':' + c.overflow + (c.clipPath !== 'none' ? '/clip' : ''));
      }
      lines.push('  обрезают: ' + (clip.join(', ') || 'никто'));
      lines.push('  ' + chain.join(' < ') + '  радиус=' + cs.borderRadius + '  рамка(тень/контур)=' + (cs.boxShadow !== 'none' || cs.outlineStyle !== 'none'));
    }
    const decos = [...document.querySelectorAll('[class*="avatarDecoration"]')];
    lines.push('  элементов avatarDecoration*: ' + decos.length + ', видимых: ' + decos.filter((d) => getComputedStyle(d).display !== 'none').length,
      '  элементов speaking_: ' + document.querySelectorAll('[class*="speaking_"]').length);
    // Окно настроек Discord (откройте его перед диагностикой): куда встраивается вкладка «Настройки мода».
    lines.push('== окно настроек Discord (вертикальные списки вкладок):');
    const navs = [...document.querySelectorAll('[role="tablist"][aria-orientation="vertical"]')];
    if (!navs.length) lines.push('  (не найдено: откройте настройки Discord и повторите диагностику)');
    navs.forEach((t) => {
      const tabs = [...t.querySelectorAll('[role="tab"]')];
      const selT = tabs.find((x) => x.getAttribute('aria-selected') === 'true');
      lines.push('  tablist: вкладок=' + tabs.length + ', наш пункт=' + !!t.querySelector('[data-lss-tab]') + ', потомки: '
        + [...t.children].slice(0, 6).map((c) => c.tagName.toLowerCase() + '.' + cn(c) + (c.getAttribute('role') ? '[' + c.getAttribute('role') + ']' : '')).join(' | '));
      lines.push('    выбранная: ' + (selT ? selT.tagName.toLowerCase() + '.' + String(selT.className).split(/\s+/).slice(0, 3).join('.') : 'нет'));
      let n = t;
      for (let i = 0; i < 6 && n; i++, n = n.parentElement) {
        const sib = n.nextElementSibling;
        lines.push('    уровень ' + i + ': ' + n.tagName.toLowerCase() + '.' + cn(n) + ' ' + n.offsetWidth + 'x' + n.offsetHeight
          + (sib ? '  сосед: ' + sib.tagName.toLowerCase() + '.' + cn(sib) + ' ' + sib.offsetWidth + 'x' + sib.offsetHeight : ''));
      }
    });
    // Якоря по тексту: у новых настроек Discord вкладки могут быть не role="tab". Берём пункты «Внешний вид» и «Выйти»
    // (и английские названия) и описываем цепочку их предков: тег, классы, role, aria-*, data-list-item-id, ширина.
    lines.push('== пункты настроек по тексту (цепочка предков):');
    const anchors = [...document.querySelectorAll('div, span, a, li, button')].filter((n) => !n.children.length && /^(Внешний вид|Выйти|Appearance|Log Out)$/.test(n.textContent.trim()) && !host.contains(n)).slice(0, 3);
    if (!anchors.length) lines.push('  (не найдено: откройте настройки Discord и повторите диагностику)');
    for (const a of anchors) {
      lines.push('  якорь «' + a.textContent.trim() + '»:');
      let n = a;
      for (let i = 0; i < 9 && n && n !== document.body; i++, n = n.parentElement) {
        const attrs = ['role', 'aria-selected', 'aria-orientation', 'aria-label', 'tabindex', 'data-list-item-id'].filter((k) => n.hasAttribute(k)).map((k) => k + '=' + String(n.getAttribute(k)).slice(0, 40)).join(' ');
        lines.push('    ' + i + ': ' + n.tagName.toLowerCase() + '.' + String(n.className && n.className.baseVal !== undefined ? n.className.baseVal : n.className).split(/\s+/).slice(0, 3).join('.')
          + '  детей=' + n.children.length + '  ' + n.offsetWidth + 'x' + n.offsetHeight + (attrs ? '  [' + attrs + ']' : '')
          + (n.nextElementSibling ? '  след: ' + n.nextElementSibling.tagName.toLowerCase() + '.' + cn(n.nextElementSibling) + ' ' + n.nextElementSibling.offsetWidth + 'x' + n.nextElementSibling.offsetHeight : ''));
      }
    }
    const titleEl = [...document.querySelectorAll('h1, h2, h3, div, span')].find((n) => !n.children.length && /^(Учётная запись|My Account)$/.test(n.textContent.trim()) && n.offsetWidth && n.getBoundingClientRect().x > 400);
    if (titleEl) {
      lines.push('  заголовок страницы настроек:');
      let n = titleEl;
      for (let i = 0; i < 7 && n && n !== document.body; i++, n = n.parentElement) lines.push('    ' + i + ': ' + n.tagName.toLowerCase() + '.' + cn(n) + ' ' + n.offsetWidth + 'x' + n.offsetHeight + (n.getAttribute('role') ? ' [role=' + n.getAttribute('role') + ']' : ''));
    }
    const panelsSection = document.querySelector('section[class*="panels_"]');
    lines.push('== блоки панели пользователя:');
    if (panelsSection) {
      [...panelsSection.children].forEach((c) => lines.push('  ' + c.tagName.toLowerCase() + '.' + String(c.className).split(/\s+/).slice(0, 3).join('.')
        + '  высота=' + c.offsetHeight + '  аватар=' + !!c.querySelector('[class*="avatarWrapper_"]')
        + '  голос=' + !!c.querySelector('[class*="rtcConnection"]') + '  скрыто=' + c.hasAttribute('data-lss-hide')));
    } else lines.push('  (панель не найдена)');
    lines.push('', 'адрес страницы (без ID): ' + location.pathname.replace(/\d{5,}/g, ':id'), 'область темы: ' + (scope ? (scope === 'dm' ? 'личные сообщения' : 'сервер') : 'не привязана'), '');

    for (const [name, x, y] of points) {
      lines.push('== ' + name + ' (' + Math.round(x) + ',' + Math.round(y) + ')');
      document.elementsFromPoint(x, y).filter((e) => e !== host).slice(0, 14).forEach((e) => lines.push(describe(e)));
    }
    // Карта фонов: на сетке 16x9 берём верхний элемент с непрозрачным фоном и считаем, какие
    // классы и цвета встречаются чаще всего. Так видно, какие области ещё не перекрашены.
    const isClear = (c) => c === 'rgba(0, 0, 0, 0)' || c === 'transparent' || /\/ 0\)$/.test(c);
    const map = new Map();
    for (let gx = 0; gx < 16; gx++) {
      for (let gy = 0; gy < 9; gy++) {
        for (const e of document.elementsFromPoint((gx + 0.5) * w / 16, (gy + 0.5) * h / 9)) {
          if (e === host) continue;
          const bgc = getComputedStyle(e).backgroundColor;
          if (isClear(bgc)) continue;
          const cls = (typeof e.className === 'string' ? e.className : '').split(/\s+/).filter(Boolean).slice(0, 2).join('.');
          const key = e.tagName.toLowerCase() + (cls ? '.' + cls : '') + '  bg=' + bgc;
          map.set(key, (map.get(key) || 0) + 1);
          break;
        }
      }
    }
    lines.push('', '== карта фонов (16x9, сколько клеток сетки занимает элемент)');
    [...map.entries()].sort((a, b) => b[1] - a[1]).slice(0, 40).forEach(([k, n]) => lines.push('  ' + String(n).padStart(3) + 'x  ' + k));
    send('diag', { text: lines.join('\n') });
    statusEl.textContent = 'отчёт сохранён';
  }

  // ---------- Вкладка «Настройки мода» в настройках Discord ----------
  // Когда пользователь открывает настройки Discord, в левый список добавляется наш пункт «Настройки мода».
  // По клику поверх правой части окна показывается наша панель со всеми функциями мода, а при выборе любого
  // другого пункта Discord наша страница убирается и родная возвращается.
  // Вёрстка по диагностике реального Discord: <nav aria-label="Страницы настроек"> … <li class="itemContainer">
  // <div class="item" role="link" data-list-item-id="settings-sidebar___…"> <div class="itemContent"> значок + текст.
  // Классы хешированные, поэтому наш пункт КЛОНИРУЕТСЯ с настоящего, а класс «выбран» определяется по тому,
  // какой класс есть только у выбранного пункта (в названии selected/active). Если Discord сменит вёрстку и
  // вкладка не появится, остаются плавающая кнопка ⚙ и Ctrl+Shift+L; «Диагностика» покажет, что не нашлось.
  function installSettingsTab(mainShadow, panelEl) {
    const MARK = 'data-lss-tab';
    const ITEM_SEL = '[data-list-item-id^="settings-sidebar___"], [data-list-item-id^="USER_SETTINGS_SIDEBAR"]';
    let tabEl = null;                 // наш пункт в списке
    let selTok = '';                  // класс выбранного пункта Discord (например selected_xxxx)
    let embed = null;                 // { host, content, posSet } пока наша страница открыта
    let saved = [];                   // пункты Discord, у которых мы временно сняли «выбрано»

    const sheet = new CSSStyleSheet();
    sheet.replaceSync(PANEL_CSS + `
      :host { all: initial; position: absolute; inset: 0; z-index: 20; display: block; overflow-y: auto; color: #e8f5ee;
        font: 13px/1.4 system-ui, 'Segoe UI', sans-serif; --a: var(--lss-accent, #00e08a);
        background: transparent; border-radius: inherit; }
      .wrap { max-width: 780px; margin: 0 auto; padding: 40px 40px 48px; }
      .head { display: flex; align-items: center; justify-content: space-between; margin-bottom: 18px; }
      .head h2 { margin: 0; font-size: 20px; color: var(--a); }
      .x { width: 34px; height: 34px; border-radius: 50%; border: 1px solid #2a2a2a; background: #111; color: #cfe5d9; font-size: 16px; cursor: pointer; }
      .x:hover { border-color: var(--a); color: #fff; }
      .panel.embedded { position: static; display: block; width: 100%; max-height: none; overflow: visible; padding: 0;
        background: transparent; border: 0; box-shadow: none; backdrop-filter: none; }
      .panel.embedded > h3 { display: none; }
      .panel.embedded .sect.on { max-width: 560px; }`);

    const visibleItems = () => [...document.querySelectorAll(ITEM_SEL)].filter((n) => !n.hasAttribute(MARK) && n.offsetWidth);

    // Правая часть окна настроек: ближайший сосед боковой колонки (или её предков) шире 300 px.
    function findContent(from) {
      let n = from.closest('nav') || from;
      for (let i = 0; i < 7 && n && n.parentElement; i++, n = n.parentElement) {
        const sib = n.nextElementSibling;
        if (sib && sib.offsetWidth > 300) return sib;
      }
      return null;
    }

    // Наша страница закрывает родную кнопку «Закрыть», поэтому у нас есть своя: она нажимает родную.
    function closeDiscordSettings() {
      const btn = [...document.querySelectorAll('[aria-label]')].find((b) => /^(закрыть|close)$/i.test(b.getAttribute('aria-label')));
      if (btn) btn.click();
      else document.dispatchEvent(new KeyboardEvent('keydown', { key: 'Escape', code: 'Escape', keyCode: 27, bubbles: true }));
    }

    // «Выбранный» вид: берём класс, который есть только у выбранного пункта; если не нашли, красим сами.
    const markSelected = (node, on) => {
      if (selTok) node.classList.toggle(selTok, on);
      else node.style.background = on ? 'color-mix(in srgb, var(--lss-accent, #00e08a) 20%, transparent)' : '';
    };

    function activate() {
      const items = visibleItems();
      const content = items.length && findContent(items[0]);
      if (!content || embed) return;
      // у выбранных пунктов Discord временно снимаем «выбрано», чтобы подсвечен был только наш
      saved = selTok ? items.filter((n) => n.classList.contains(selTok)) : [];
      saved.forEach((n) => n.classList.remove(selTok));
      markSelected(tabEl, true);

      const posSet = getComputedStyle(content).position === 'static';
      if (posSet) content.style.position = 'relative';
      const h = document.createElement('div');
      const root = h.attachShadow({ mode: 'closed' });
      root.adoptedStyleSheets = [sheet];
      const x = el('button', { class: 'x', title: 'Закрыть', text: '✕' });
      x.addEventListener('click', closeDiscordSettings);
      panelEl.classList.add('embedded');
      root.append(el('div', { class: 'wrap' }, el('div', { class: 'head' }, el('h2', { text: 'by wess_on' }), x), panelEl));
      // Родное содержимое прячем (оно остаётся в памяти Discord), а наша страница прозрачная: сквозь неё видны
      // фон окна и обои, как у родных страниц настроек.
      const hidden = [...content.children].map((c) => [c, c.style.visibility]);
      hidden.forEach(([c]) => { c.style.visibility = 'hidden'; });
      content.appendChild(h);
      embed = { host: h, content, posSet, hidden };
    }

    function deactivate() {
      if (!embed) return;
      const { host: h, content, posSet, hidden } = embed;
      embed = null;
      hidden.forEach(([c, v]) => { c.style.visibility = v; });
      mainShadow.append(panelEl);                    // панель возвращается к плавающей кнопке
      panelEl.classList.remove('embedded');
      h.remove();
      if (posSet) content.style.position = '';
      if (tabEl) markSelected(tabEl, false);
      saved.forEach((n) => { if (n.isConnected && selTok) n.classList.add(selTok); });
      saved = [];
    }

    // Добавляет пункт, если окно настроек открыто и пункта ещё нет; убирает нашу страницу, если окно закрыли.
    function ensure() {
      if (tabEl && tabEl.isConnected && (!embed || embed.host.isConnected)) return;
      const items = visibleItems();
      if (items.length < 6) { if (embed) deactivate(); return; }
      if (embed && !embed.host.isConnected) deactivate();
      const tpl = items[0];
      const nav = tpl.closest('nav') || tpl.parentElement;
      if (nav.querySelector('[' + MARK + ']')) return;

      // Класс «выбран»: токен с selected/active в названии, который есть у части пунктов, но не у всех.
      const count = new Map();
      for (const n of items) for (const t of n.classList) count.set(t, (count.get(t) || 0) + 1);
      selTok = [...count].find(([t, c]) => /selected|active/i.test(t) && c < items.length)?.[0] || '';

      // Контейнер пункта (li.itemContainer) клонируем целиком; без него клонируем сам пункт.
      const li = tpl.closest('li');
      const box = (li && li.contains(tpl) && li.parentElement) ? li : tpl;
      const clone = box.cloneNode(true);
      const item = clone.matches(ITEM_SEL) ? clone : clone.querySelector(ITEM_SEL);
      if (!item) return;
      [...clone.children].forEach((c) => { if (c !== item && !c.contains(item)) c.remove(); });   // без вложенных подпунктов
      for (const a of ['id', 'data-list-item-id', 'aria-controls', 'href']) item.removeAttribute(a);
      if (selTok) item.classList.remove(selTok);
      item.removeAttribute('style');
      item.setAttribute(MARK, '1');
      const leaves = [...item.querySelectorAll('*')].filter((n) => !n.children.length && n.textContent.trim());
      if (leaves.length) {
        const text = leaves[0];
        text.textContent = 'by wess_on';
        leaves.slice(1).forEach((n) => n.remove());
        // значок: вместо иконки родного пункта ставим шестерёнку
        const content = text.parentElement;
        const icon = [...content.children].find((c) => c !== text && !c.contains(text));
        if (icon) { icon.replaceChildren(document.createTextNode('⚙')); icon.style.cssText = 'display:grid;place-items:center;width:20px;text-align:center;'; }
      } else item.textContent = 'by wess_on';
      item.addEventListener('click', (e) => { e.stopPropagation(); e.preventDefault(); activate(); });
      tabEl = item;
      box.parentElement.prepend(clone);

      // Любой другой пункт Discord: убираем нашу страницу ДО того, как Discord покажет свою.
      nav.addEventListener('click', (e) => {
        const t = e.target.closest && e.target.closest(ITEM_SEL);
        if (t && embed) deactivate();
      }, true);
    }

    let queued = false;
    new MutationObserver(() => {
      if (tabEl && tabEl.isConnected && (!embed || embed.host.isConnected)) return;
      if (queued) return;
      queued = true;
      setTimeout(() => { queued = false; try { ensure(); } catch { /* вёрстка Discord другая: плавающая кнопка остаётся */ } }, 250);
    }).observe(document.documentElement, { childList: true, subtree: true });
    ensure();
  }

  function buildUI() {
    host = el('div', { id: 'lss-ds-root', 'data-corner': settings.corner });
    // mode: 'closed': страница не может залезть в наш shadow DOM и подменить элементы.
    const shadow = host.attachShadow({ mode: 'closed' });
    const sheet = new CSSStyleSheet();
    sheet.replaceSync(PANEL_CSS);
    shadow.adoptedStyleSheets = [sheet];

    const fab = el('button', { class: 'fab', title: 'Настройки интерфейса', text: '⚙' });
    const resetBtn = el('button', { class: 'reset', text: 'Сбросить по умолчанию' });
    const diagStatus = el('span', { text: '', style: 'margin-left:8px;color:#9bb5a7;font-size:12px' });
    const diagBtn = el('button', { class: 'btn', text: 'Диагностика интерфейса', style: 'flex:none;padding:6px 10px' });
    diagBtn.addEventListener('click', () => runDiagnostics(diagStatus));

    // Вкладки: у каждой свой набор строк.
    const sections = {
      style: el('div', { class: 'sect on' },
        presetsRow(),
        accentRow(),
        selectRow('bgStyle', 'Стиль фона', BG_OPTIONS),
        sliderRow('tint', 'Оттенок в фонах', 0, 16, ''),
        sliderRow('radius', 'Скругление', 0, 24, 'px'),
        selectRow('font', 'Шрифт', FONT_OPTIONS),
        fontFileRow()),
      bg: el('div', { class: 'sect' },
        ...wallpaperRows(),
        sliderRow('wallpaperDim', 'Затемнение картинки', 0, 90, '%'),
        sliderRow('panelAlpha', 'Непрозрачность панелей', 20, 100, '%'),
        toggleRow('glassPanes', 'Стекло: размытие за панелями', 'Нужны обои. Нагружает видеокарту.'),
        sliderRow('blur', 'Сила размытия', 0, 30, 'px')),
      fx: el('div', { class: 'sect' },
        toggleRow('glow', 'Свечение элементов'),
        toggleRow('animations', 'Плавные эффекты и пульсация значков'),
        toggleRow('borderAnim', 'Переливающаяся рамка поля ввода'),
        toggleRow('pageTransitions', 'Плавные переходы между страницами'),
        toggleRow('liveGlow', 'Живое свечение (анимация фона)'),
        toggleRow('cursorLight', 'Свет за курсором'),
        selectRow('particles', 'Частицы', PARTICLE_OPTIONS)),
      profile: el('div', { class: 'sect' },
        el('div', { class: 'hint', text: 'Карточка вашего профиля (всплывающая и окно профиля). Баннер, аватар и эффекты профиля остаются как вы их настроили в Discord.', style: 'margin-bottom:10px' }),
        toggleRow('profileGlass', 'Прозрачная карточка профиля'),
        sliderRow('profileAlpha', 'Непрозрачность корпуса', 10, 100, '%'),
        sliderRow('profileBlur', 'Размытие за карточкой', 0, 30, 'px'),
        toggleRow('profileOwnColors', 'Цвета из вашей темы профиля', 'Выключено: карточка красится нашим акцентом.'),
        toggleRow('profileBorder', 'Акцентная рамка и свечение')),
      avatars: el('div', { class: 'sect' },
        el('h4', { text: 'Аватарки' }),
        selectRow('avatarShape', 'Форма аватарок', AVATAR_SHAPES),
        selectRow('avatarFrame', 'Рамка аватарок', AVATAR_FRAMES),
        el('div', { class: 'hint', text: '«Как у Discord» оставляет вашу рамку из Discord. Любой другой вариант вырезает родную рамку и рисует нашу (у всех аватарок, в том числе вашей).', style: 'margin-bottom:6px' }),
        el('h4', { text: 'Сообщения' }),
        selectRow('messageStyle', 'Вид сообщений', MESSAGE_STYLES),
        el('h4', { text: 'Голосовые каналы' }),
        selectRow('speakingStyle', 'Подсветка говорящих', SPEAKING_STYLES),
        el('div', { class: 'hint', text: 'Экспериментально: подгоняется под вашу версию Discord. Если рамка или форма выглядит неправильно, нажмите «Диагностика» на вкладке «Ещё».' })),
      auto: el('div', { class: 'sect' },
        el('h4', { text: 'Тема сервера' }),
        serverThemeRow(),
        el('div', { class: 'hint', text: 'Если включить, изменения на вкладках «Стиль» и «Эффекты» (цвет, фон, скругление, шрифт, частицы) будут действовать только на этом сервере. Остальные серверы остаются как есть.', style: 'margin-bottom:6px' }),
        el('h4', { text: 'Расписание' }),
        scheduleToggleRow(),
        selectRow('dayPreset', 'Днём', PRESET_STYLES.map((p) => [p.name, p.name])),
        selectRow('dayStart', 'День начинается в', HOUR_OPTIONS, true),
        selectRow('nightPreset', 'Ночью', PRESET_STYLES.map((p) => [p.name, p.name])),
        selectRow('nightStart', 'Ночь начинается в', HOUR_OPTIONS, true),
        el('div', { class: 'hint', text: 'На границе дня и ночи один раз применяется выбранный готовый стиль. Ваши правки между границами не перезаписываются.' })),
      hide: el('div', { class: 'sect' },
        el('div', { class: 'hint', text: 'Скрытие частей интерфейса Discord. Вкладки ищутся по адресу или названию. Если что-то не скрылось, нажмите «Диагностика» на вкладке «Ещё».', style: 'margin-bottom:10px' }),
        el('h4', { text: 'Вкладки в личных сообщениях' }),
        toggleRow('hideNitro', 'Nitro'),
        toggleRow('hideShop', 'Магазин'),
        toggleRow('hideQuests', 'Задания'),
        toggleRow('hideMessageRequests', 'Запросы общения'),
        el('h4', { text: 'Остальное' }),
        toggleRow('hideQuestWidget', 'Карточка заданий внизу слева', 'Экспериментально: прячет блок над строкой пользователя.'),
        toggleRow('hideActiveNow', 'Колонка «Активные контакты»'),
        toggleRow('hideStreamerBanner', 'Плашка «Режим стримера»'),
        toggleRow('hideGiftButton', 'Кнопка подарка в поле ввода')),
      plugins: el('div', { class: 'sect' }, pluginsSection()),
      more: el('div', { class: 'sect' },
        ...setsRows(),
        el('h4', { text: 'Заставка запуска' }),
        toggleRow('splashEnabled', 'Показывать заставку при запуске', 'При автозапуске в свёрнутом режиме заставка не показывается. Изменения действуют при следующем запуске.'),
        selectRow('splashStyle', 'Оформление заставки', [['glow', 'Свечение'], ['minimal', 'Минимализм'], ['sakura', 'Сакура']]),
        splashColorRow(),
        textRow('splashTitle', 'Надпись на заставке', 'Оставьте пустой, чтобы использовать стандартную надпись.', 'Запускаем кастомный Discord', 80),
        el('h4', { text: 'Прочее' }),
        selectRow('shortcutIcon', 'Значок ярлыка (рабочий стол и автозагрузка)', ICON_OPTIONS),
        el('div', { class: 'hint', text: 'Меняет значок самих ярлыков «Discord (custom)»: родной значок Discord плюс украшение. Окно и значок в панели задач остаются родными.' }),
        autostartRow(),
        toggleRow('showFab', 'Плавающая кнопка ⚙ поверх окна', 'По умолчанию выключена: все настройки лежат здесь, в настройках Discord, во вкладке «by wess_on». Запасной вход, если вкладка пропадёт после обновления Discord: Ctrl+Shift+L.'),
        selectRow('corner', 'Положение кнопки ⚙', CORNERS),
        toggleRow('stubAnalytics', 'Заглушка аналитики в окне', 'Запросы аналитики не отправляются вовсе, а Discord считает их доставленными (без повторов). Сетевая блокировка остаётся при любом выборе.'),
        el('div', { class: 'row' }, diagBtn, diagStatus),
        resetBtn),
    };
    const tabDefs = [['style', 'Стиль'], ['bg', 'Фон'], ['fx', 'Эффекты'], ['profile', 'Профиль'], ['avatars', 'Аватары'], ['auto', 'Авто'], ['hide', 'Лишнее'], ['plugins', 'Плагины'], ['more', 'Ещё']];
    const tabButtons = tabDefs.map(([id, label]) => {
      const b = el('button', { class: 'tab' + (id === 'style' ? ' on' : ''), text: label });
      b.addEventListener('click', () => {
        tabButtons.forEach((x, i) => x.classList.toggle('on', tabDefs[i][0] === id));
        Object.entries(sections).forEach(([k, node]) => node.classList.toggle('on', k === id));
      });
      return b;
    });

    const credits = el('div', { class: 'credits' },
      el('span', { text: 'by wess' }), document.createTextNode(' · creator wess_on'));
    panel = el('div', { class: 'panel' }, el('h3', { text: 'Настройки интерфейса' }), el('div', { class: 'tabs' }, ...tabButtons), credits, ...Object.values(sections));

    const toggle = (open) => {
      panel.classList.toggle('open', open);
      fab.classList.toggle('open', open);
    };
    fab.addEventListener('click', (e) => { e.stopPropagation(); toggle(!panel.classList.contains('open')); });
    panel.addEventListener('click', (e) => e.stopPropagation());
    // Клик вне панели и Esc закрывают её.
    document.addEventListener('click', () => toggle(false));
    document.addEventListener('keydown', (e) => { if (e.key === 'Escape') toggle(false); });
    // Ctrl+Shift+L: открыть плавающую панель, даже если кнопка ⚙ скрыта (запасной вход, если вкладка в настройках не появилась).
    document.addEventListener('keydown', (e) => {
      if (e.ctrlKey && e.shiftKey && e.code === 'KeyL' && !panel.classList.contains('embedded')) { e.preventDefault(); toggle(!panel.classList.contains('open')); }
    });

    resetBtn.addEventListener('click', async () => {
      globalSettings = { ...defaults }; // сбрасываются и общие настройки, и темы серверов, и расписание
      settings = effective();
      wallpaperData = null;
      unmountLive();
      await idbDel('live').catch(() => {});
      await idbDel('font').catch(() => {});
      if (fontFace) { document.fonts.delete(fontFace); fontFace = null; }
      send('reset');
      applySettings(settings);
      host.style.setProperty('--a', settings.accent);
      refreshAll();
    });

    // Слои эффектов: частицы, свет за курсором, «живое свечение» (лежат под кнопкой и панелью).
    fx = { canvas: el('canvas', { class: 'particles' }), cursor: el('div', { class: 'cursor' }) };
    const markText = 'by wess · creator wess_on';
    const authorMark = el('div', { class: 'author-mark', text: markText });
    shadow.append(el('div', { class: 'fx' }, el('i'), el('i')), fx.canvas, fx.cursor, authorMark, fab, panel);
    // Защита авторской метки от случайного удаления из закрытого Shadow DOM (без циклов и нагрузки).
    let restoringMark = false;
    const ensureAuthorMark = () => {
      if (restoringMark) return;
      restoringMark = true;
      try {
        if (!authorMark.parentNode) shadow.appendChild(authorMark);
        if (authorMark.textContent !== markText) authorMark.textContent = markText;
      } finally {
        restoringMark = false;
      }
    };
    new MutationObserver(ensureAuthorMark).observe(shadow, { childList: true });
    host.dataset.fx = settings.liveGlow ? '1' : '0';
    host.dataset.fab = settings.showFab ? '1' : '0';
    installSettingsTab(shadow, panel);

    // Свет за курсором: обновляем позицию не чаще одного раза за кадр.
    let pending = false;
    document.addEventListener('mousemove', (e) => {
      if (!settings.cursorLight || pending) return;
      pending = true;
      requestAnimationFrame(() => {
        fx.cursor.style.transform = `translate3d(${e.clientX}px, ${e.clientY}px, 0)`;
        pending = false;
      });
    }, { passive: true });

    host.style.setProperty('--a', settings.accent);
    controls.accent();
    document.documentElement.appendChild(host);
    syncEffects();
    syncHides(settings);                  // страница к этому моменту уже есть: подключаем скрытие вкладок
    tickSchedule();                       // расписание: сразу и затем раз в минуту
    setInterval(tickSchedule, 60000);
  }

  // ---------- Запуск ----------

  let startupReveal = null;

  // Скрипт стартует раньше, чем у страницы появляется <html>, поэтому ждём корневой элемент.
  function whenRootReady() {
    if (document.documentElement) return Promise.resolve();
    return new Promise((resolve) => {
      const obs = new MutationObserver(() => {
        if (document.documentElement) { obs.disconnect(); resolve(); }
      });
      obs.observe(document, { childList: true });
    });
  }

  // Лаунчер вызывает init после сообщения 'hello' и setTheme при каждом сохранении файла темы.
  window.__lss = {
    prepareReveal() {
      if (startupReveal) startupReveal.cancel();
      startupReveal = null;
      if (!document.documentElement || window.matchMedia('(prefers-reduced-motion: reduce)').matches) return;
      startupReveal = document.documentElement.animate(
        [
          { opacity: 0, transform: 'perspective(1400px) translate3d(0, 18px, -70px) rotateX(2deg)' },
          { opacity: 1, transform: 'perspective(1400px) translate3d(0, 0, 0) rotateX(0deg)' },
        ],
        { duration: 850, easing: 'cubic-bezier(.16, 1, .3, 1)', fill: 'both' },
      );
      startupReveal.pause();
      startupReveal.currentTime = 0;
      startupReveal.onfinish = () => { if (startupReveal) { startupReveal.cancel(); startupReveal = null; } };
    },
    playReveal() {
      if (startupReveal) startupReveal.play();
    },
    async init(payload) {
      await whenRootReady();
      globalSettings = payload.settings;
      defaults = payload.defaults;
      PRESET_STYLES = payload.presets || [];
      autostart = !!payload.autostart;
      scope = currentScope();
      settings = effective();
      wallpaperData = payload.wallpaper || null;
      themeSheet.replaceSync(payload.themeCss || '');
      applySettings(settings);
      const mount = () => { if (!host) buildUI(); send('ready'); };
      if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', mount, { once: true });
      else mount();
      if (settings.liveWallpaper) loadLiveFromStorage();
      loadCustomFont().then((ok) => { if (ok) { applySettings(settings); if (controls.fontFile) controls.fontFile(); } });
    },
    setTheme(css) {
      themeSheet.replaceSync(css || '');
    },
    // Выбор файла живых обоев и шрифта тем же путём, что и кнопки в панели (используется и для проверок).
    setLiveWallpaper: setLive,
    setCustomFont,
    // Лаунчер присылает актуальные настройки целиком (после применения набора или импорта файла).
    applyExternal(next) {
      globalSettings = next;
      settings = effective();
      applySettings(settings);
      if (host) host.style.setProperty('--a', settings.accent);
      refreshAll();
    },
    // Лаунчер сообщает актуальное состояние автозапуска (после включения или выключения галочки).
    setAutostart(v) {
      autostart = v === true || v === 'true';
      if (controls.autostart) controls.autostart();
    },
    // Короткое сообщение лаунчера в строку состояния блока «Наборы настроек».
    notify(text) {
      if (setsStatus) setsStatus.textContent = text;
    },
  };

  // Привязка lssBridge появляется чуть позже начала страницы: повторяем 'hello', пока не дойдёт.
  let tries = 0;
  const hello = setInterval(() => {
    if (typeof window.lssBridge === 'function') {
      clearInterval(hello);
      send('hello');
    } else if (++tries > 100) {
      clearInterval(hello);
    }
  }, 100);
})();
