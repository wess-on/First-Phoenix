// Шаблон плагина. Этот файл выполняется внутри страницы Discord как тело функции function (api) { … }.
// Всё, что создано через api (стили, слушатели, таймеры…), убирается само при выключении плагина.

api.toast(api.settings.get('greeting'));

// Стили плагина: update() меняет их на лету.
const style = api.css('');
const paint = () => style.update(api.settings.get('outline')
  ? '[class*="channelTextArea_"] { outline: 1px dashed var(--lss-accent, #3ddc84) !important; outline-offset: 2px; }'
  : '');
paint();

// Реакция на смену настройки в панели.
api.settings.onChange(paint);

// Реакция на появление элементов (и уже существующих): здесь просто помечаем поле ввода атрибутом.
api.onElement('[class*="channelTextArea_"]', (el) => {
  el.setAttribute('data-hello-plugin', '1');
  return () => el.removeAttribute('data-hello-plugin');     // уборка при выключении
});
