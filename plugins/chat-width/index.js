// Передаёт значение настройки в CSS-переменную, а сами стили лежат в style.css.
const apply = () => document.documentElement.style.setProperty('--cw-width', api.settings.get('width') + 'px');
apply();
api.settings.onChange(apply);
api.onDispose(() => document.documentElement.style.removeProperty('--cw-width'));
