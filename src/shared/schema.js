// Общая схема настроек интерфейса. Используется и оболочкой (src/main), и лаунчером
// для официального Discord (launcher/). Файл без зависимостей от Electron.
// Значения проверяются на стороне, которая их сохраняет: страница — недоверенная сторона.

const PRESET_STYLES = require('./presets');
const PRESET_NAMES = PRESET_STYLES.map(style => style.name);

// Настройки, которые можно переопределить для отдельного сервера (или личных сообщений).
const SERVER_KEYS = ['accent', 'bgStyle', 'tint', 'radius', 'glow', 'font', 'particles', 'liveGlow', 'cursorLight', 'borderAnim'];

const DEFAULTS = Object.freeze({
  accent: '#00e08a', // акцентный цвет
  radius: 12,        // скругление, px
  blur: 18,          // размытие «стекла», px
  glow: true,        // свечение
  corner: 'br',      // угол кнопки: tl / tr / bl / br
  shortcutIcon: 'default', // значок ярлыков «Discord (custom)»: default или один из стилей (см. launcher/icons.js)
  showFab: false,    // плавающая кнопка ⚙ поверх окна (по умолчанию выключена: всё лежит в настройках Discord, вкладка «by wess_on»)
  splashEnabled: true, // показывать заставку при обычном запуске
  splashStyle: 'glow', // оформление заставки
  splashColor: '#ed91ca', // цвет полосы и акцента заставки
  splashTitle: 'Запускаем кастомный Discord', // надпись заставки
  bgStyle: 'glow',   // стиль фона: flat / glow / aurora / grid
  tint: 6,           // насыщенность оттенка в фонах, 0..16
  font: 'discord',   // шрифт интерфейса: discord / segoe / trebuchet / georgia / consolas / custom (из файла)
  wallpaper: false,  // включена ли своя картинка на фоне (сама картинка хранится отдельно)
  panelAlpha: 70,    // непрозрачность панелей поверх картинки, % (меньше — виднее картинка)
  wallpaperDim: 50,  // затемнение самой картинки, % (чтобы текст читался на любой картинке)
  animations: true,  // плавные эффекты при наведении (серверы, каналы, кнопки)
  liveGlow: false,   // «живое свечение»: медленно дрейфующие пятна света поверх окна
  liveWallpaper: false, // живые обои: видео (.webm) или GIF (файл хранится в IndexedDB страницы)
  autoAccent: false, // при выборе картинки автоматически брать акцент из её цвета
  particles: 'off',  // частицы поверх окна: off / snow / sakura / fireflies / matrix
  cursorLight: false, // мягкий свет, следующий за курсором
  borderAnim: true,  // переливающаяся рамка поля ввода и подсветка активного канала
  pageTransitions: true, // плавное появление страницы при переходе
  glassPanes: false, // «стекло»: размытие того, что лежит за панелями (нужны обои)
  stubAnalytics: true,    // заглушка аналитики внутри страницы (запросы не покидают окно)
  // Карточка профиля настраивается отдельно от остального интерфейса:
  profileGlass: true,     // прозрачный корпус карточки профиля (баннер, аватар и эффекты не трогаем)
  profileAlpha: 45,       // непрозрачность корпуса карточки, %
  profileBlur: 14,        // размытие за карточкой, px
  profileOwnColors: true, // красить корпус цветами вашей темы профиля (иначе наш акцент)
  profileBorder: true,    // акцентная рамка и свечение вокруг карточки
  // «Убрать лишнее»: скрытие частей интерфейса Discord
  hideNitro: false,         // вкладка Nitro в личных сообщениях
  hideShop: false,          // вкладка «Магазин»
  hideQuests: false,        // вкладка «Задания»
  hideMessageRequests: false, // вкладка «Запросы общения»
  hideQuestWidget: false,   // карточка заданий над панелью пользователя
  hideActiveNow: false,     // правая колонка «Активные контакты»
  hideStreamerBanner: false, // плашка «Режим стримера включён»
  hideGiftButton: false,    // кнопка подарка в поле ввода
  // Своя тема для каждого сервера: { "<id сервера>" или "dm": { accent, bgStyle, ... } }
  serverThemes: {},
  // Аватарки, сообщения, говорящие в голосе
  avatarShape: 'default',   // форма аватарок: default / round / squircle / square
  avatarFrame: 'original',  // рамка аватарок: original (рамка Discord) / none / ring / glow / rainbow / dashed / double
  messageStyle: 'default',  // вид сообщений: default / bubbles / cards
  speakingStyle: 'original', // подсветка говорящих: original / ring / pulse / neon
  // Наборы настроек: { "<название>": { ...визуальные настройки } }
  profiles: {},
  // Смена стиля по времени суток
  schedule: false,        // включено ли расписание
  dayStart: 7,            // час начала «дня» (0..23)
  nightStart: 21,         // час начала «ночи» (0..23)
  dayPreset: 'Sakura',    // готовый стиль днём
  nightPreset: 'Matrix',  // готовый стиль ночью
  scheduleLast: '',       // какой период уже применён: '', 'day' или 'night' (чтобы не перезаписывать ваши правки)
});

const bool = (v) => typeof v === 'boolean';
const hour = (v) => Number.isInteger(v) && v >= 0 && v <= 23;

// Описание допустимых значений для каждого ключа.
const VALIDATORS = {
  accent: (v) => typeof v === 'string' && /^#[0-9a-f]{6}$/i.test(v),
  radius: (v) => Number.isInteger(v) && v >= 0 && v <= 24,
  blur: (v) => Number.isInteger(v) && v >= 0 && v <= 30,
  glow: bool,
  corner: (v) => ['tl', 'tr', 'bl', 'br'].includes(v),
  showFab: bool,
  splashEnabled: bool,
  splashStyle: (v) => ['glow', 'minimal', 'sakura'].includes(v),
  splashColor: (v) => typeof v === 'string' && /^#[0-9a-f]{6}$/i.test(v),
  splashTitle: (v) => typeof v === 'string' && v.length <= 80 && !/[\u0000-\u001f\u007f]/.test(v),
  shortcutIcon: (v) => ['default', 'pumpkin', 'ghost', 'bat', 'witch', 'web', 'skull', 'moon', 'santa', 'sakura', 'neon'].includes(v),
  bgStyle: (v) => ['flat', 'glow', 'aurora', 'grid'].includes(v),
  tint: (v) => Number.isInteger(v) && v >= 0 && v <= 16,
  font: (v) => ['discord', 'segoe', 'trebuchet', 'georgia', 'consolas', 'custom'].includes(v),
  wallpaper: bool,
  panelAlpha: (v) => Number.isInteger(v) && v >= 20 && v <= 100,
  wallpaperDim: (v) => Number.isInteger(v) && v >= 0 && v <= 90,
  animations: bool,
  liveGlow: bool,
  liveWallpaper: bool,
  autoAccent: bool,
  particles: (v) => ['off', 'snow', 'sakura', 'fireflies', 'matrix'].includes(v),
  cursorLight: bool,
  borderAnim: bool,
  pageTransitions: bool,
  glassPanes: bool,
  stubAnalytics: bool,
  profileGlass: bool,
  profileAlpha: (v) => Number.isInteger(v) && v >= 10 && v <= 100,
  profileBlur: (v) => Number.isInteger(v) && v >= 0 && v <= 30,
  profileOwnColors: bool,
  profileBorder: bool,
  hideNitro: bool,
  hideShop: bool,
  hideQuests: bool,
  hideMessageRequests: bool,
  hideQuestWidget: bool,
  hideActiveNow: bool,
  hideStreamerBanner: bool,
  hideGiftButton: bool,
  schedule: bool,
  dayStart: hour,
  nightStart: hour,
  dayPreset: (v) => PRESET_NAMES.includes(v),
  nightPreset: (v) => PRESET_NAMES.includes(v),
  scheduleLast: (v) => ['', 'day', 'night'].includes(v),
  avatarShape: (v) => ['default', 'round', 'squircle', 'square'].includes(v),
  avatarFrame: (v) => ['original', 'none', 'ring', 'glow', 'rainbow', 'dashed', 'double', 'spin', 'sparks', 'flame', 'halo'].includes(v),
  messageStyle: (v) => ['default', 'bubbles', 'cards'].includes(v),
  speakingStyle: (v) => ['original', 'ring', 'pulse', 'neon'].includes(v),
};

// Что входит в «набор настроек» (сохранённый вид): только внешний вид, без картинок и расписания.
// Картинки, живые обои и шрифт из файла лежат отдельно и в набор не попадают.
const PROFILE_KEYS = ['accent', 'radius', 'blur', 'glow', 'bgStyle', 'tint', 'animations', 'liveGlow', 'particles', 'cursorLight',
  'borderAnim', 'pageTransitions', 'glassPanes', 'panelAlpha', 'wallpaperDim', 'profileGlass', 'profileAlpha', 'profileBlur',
  'profileOwnColors', 'profileBorder', 'avatarShape', 'avatarFrame', 'messageStyle', 'speakingStyle',
  'hideNitro', 'hideShop', 'hideQuests', 'hideMessageRequests', 'hideQuestWidget', 'hideActiveNow', 'hideStreamerBanner', 'hideGiftButton'];
// Шрифт входит в набор, только если он не «из файла» (файл в набор не кладётся).
const profileFont = (v) => v !== 'custom' && VALIDATORS.font(v);

// Темы серверов: ключ — id сервера (число) или "dm", значение — только разрешённые настройки.
// Не больше 300 записей, чтобы страница не могла раздуть файл настроек.
function sanitizeServerThemes(value) {
  const out = {};
  if (!value || typeof value !== 'object') return out;
  let count = 0;
  for (const [id, patch] of Object.entries(value)) {
    if (!/^(\d{5,25}|dm)$/.test(id) || !patch || typeof patch !== 'object') continue;
    const clean = {};
    for (const key of SERVER_KEYS) {
      if (key in patch && VALIDATORS[key](patch[key])) clean[key] = patch[key];
    }
    if (Object.keys(clean).length) {
      out[id] = clean;
      if (++count >= 300) break;
    }
  }
  return out;
}

// Названия наборов: буквы, цифры, пробел, точка, дефис, подчёркивание; до 24 символов. Не больше 20 наборов.
const PROFILE_NAME = /^[\p{L}\p{N} ._-]{1,24}$/u;
function sanitizeProfiles(value) {
  const out = {};
  if (!value || typeof value !== 'object') return out;
  let count = 0;
  for (const [name, snapshot] of Object.entries(value)) {
    if (!PROFILE_NAME.test(name) || !snapshot || typeof snapshot !== 'object') continue;
    const clean = {};
    for (const key of PROFILE_KEYS) {
      if (key in snapshot && VALIDATORS[key](snapshot[key])) clean[key] = snapshot[key];
    }
    if ('font' in snapshot && profileFont(snapshot.font)) clean.font = snapshot.font;
    out[name] = clean;
    if (++count >= 20) break;
  }
  return out;
}

// Оставляем только известные ключи с корректными значениями.
function sanitize(patch) {
  const clean = {};
  if (!patch || typeof patch !== 'object') return clean;
  for (const key of Object.keys(VALIDATORS)) {
    if (key in patch && VALIDATORS[key](patch[key])) clean[key] = patch[key];
  }
  if ('serverThemes' in patch) clean.serverThemes = sanitizeServerThemes(patch.serverThemes);
  if ('profiles' in patch) clean.profiles = sanitizeProfiles(patch.profiles);
  return clean;
}

module.exports = { DEFAULTS, VALIDATORS, SERVER_KEYS, PROFILE_KEYS, PRESET_NAMES, PROFILE_NAME, sanitize, sanitizeServerThemes, sanitizeProfiles };
