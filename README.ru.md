![First Phoenix · Discord themes & effects · by wess_on](screenshots/first-phoenix.jpg)

[English](README.md) · **Русский**　 / 　[Последний релиз](https://github.com/wess-on/First-Phoenix/releases/latest)　 / 　[Discord · wess_on](https://discord.com/users/1378771734273982554)

# First Phoenix для Linux и Android

**[Скачать для Linux](https://github.com/wess-on/First-Phoenix/releases/download/v1.2.0/First-Phoenix-linux-x86_64.tar.gz)** · **[Скачать APK для Android](https://github.com/wess-on/First-Phoenix/releases/download/v1.2.1/First-Phoenix.apk)** · [Classic для Windows и Linux](https://github.com/wess-on/First-Phoenix/releases/tag/v1.0.0)

First Phoenix проверяет устройство перед запуском Discord Phoenix или установкой Android-сборки. Нажмите **«Совместимость»** на карточке Linux или Android, чтобы посмотреть результаты и подсказки. Если обязательная проверка не прошла, лаунчер покажет причину и заблокирует действие.

![Окно First Phoenix на Linux с подключённым Android-планшетом](screenshots/launcher-linux.png)

## Как установить лаунчер

### Linux x86-64 · Wayland

Нужны официальный клиент Discord Phoenix, Python 3.11+, PyGObject, GTK 4, libadwaita 1.4+ и [библиотеки нативного модуля](docs/PHOENIX-PUBLIC.md). Скачайте архив для Linux. Сравните его SHA-256 с [контрольной суммой в релизе](https://github.com/wess-on/First-Phoenix/releases/tag/v1.2.0). Запустите команды из папки загрузки.

```bash
sha256sum First-Phoenix-linux-x86_64.tar.gz
tar -xzf First-Phoenix-linux-x86_64.tar.gz
cd First-Phoenix-linux-x86_64
bash install.sh
```

Откройте **First Phoenix** из меню приложений. Полностью закройте Discord, включая значок в трее. Нажмите **«Запустить Discord»** на карточке Linux. Для настройки оформления откройте **Настройки пользователя → by wess_on** или нажмите **F8**. Внутри архива уже есть подписанный нативный модуль v1.1.0.

- Установщик работает без sudo в папке данных пользователя. Для запуска без установки выполните `bash tools/phoenix-launcher.sh` из распакованной папки.
- Лаунчер проверяет архитектуру процессора, соединение с Wayland, формат исполняемых файлов и доступность библиотек. Для нестандартного пути задайте `DISCORD_PHOENIX_BIN`. Клавиша **F5** повторяет проверку.
- Команда `bash tools/phoenix-launcher.sh --check-json` показывает результат без окна. Перед публикацией отчёта уберите пути и серийные номера.
- Успешная проверка подтверждает готовность окружения. После обновления Discord отдельные функции могут работать иначе.

### Android · телефон или планшет

1. Установите **First-Phoenix.apk** и откройте First Phoenix. Сам лаунчер работает с Android 9. Он проверит версию ОС, архитектуру, свободное место и установленный Discord. Для **мода parity-v30 нужны Android 13 или новее и поддержка arm64-v8a**.
2. Нажмите **«Скачать и установить»**, оставьте поле ссылки пустым и нажмите **«Скачать»**. При запросе разрешите установку из First Phoenix и повторите действие. Лаунчер 1.2.1 скачает parity-v30 (244 МиБ) через Cloudflare Worker, проверит все шесть APK и передаст комплект Android для подтверждения.
3. Если сборка уже установлена, выберите **«Запустить Discord»** или **«Проверить загрузку»**. Проверка скачивает архив без установки. В качестве запасного источника можно использовать прямую HTTPS-ссылку на ZIP или шесть локальных APK.

Если подпись отличается или уже установлена более новая версия Discord, обновление блокируется. Лаунчер не удаляет приложения. Обновить официальный Discord из Google Play этим комплектом поверх другой подписи нельзя. Для установки с Linux через ADB выберите нужное устройство на вкладке Android. [Структура папки APK и подробная инструкция](docs/LAUNCHER.md).

### Classic · Windows и Linux

Classic доступен отдельно в [релизе v1.0.0](https://github.com/wess-on/First-Phoenix/releases/tag/v1.0.0). Выберите файл Classic для своей системы и следуйте инструкции ниже.

> First Phoenix — неофициальная модификация. Используйте её на свой риск. На Linux мод работает в памяти, на Android используется локально подписанный пакет Discord. Платные функции не открываются.


## Как выглядят настройки

![Два сменяющихся скриншота настроек Phoenix и Classic](screenshots/settings.gif)

Скриншоты в полном размере · [Phoenix](screenshots/phoenix-settings.png) · [Classic](screenshots/classic-settings.png)

## Возможности

### Нативный модуль Phoenix для Linux
- **Встроенная вкладка `by wess_on` прямо в Настройках Discord:** 6 разделов (`Стиль | Фон | Эффекты | Лишнее | Ещё | Плагины`), полноразмерная страница с полным скрытием родной правой вкладки (без просвечивания), прокрутка колёсиком, резервная плавающая пилюля и хоткей `F8` / `Ctrl+Shift+L`.
- **Темы на лету (в RAM):** 8 готовых стилей (`Sakura`, `Matrix`, `Cyberpunk`, `Ocean`, `Winter`, `Sunset`, `Crimson`, `Чистый`), 8 быстрых акцентов, насыщенность фона (`0..16`).
- **Настоящие обои и прозрачность:** загрузка локальных JPEG/PNG под полупрозрачные панели Discord (`panelAlpha 5..100%`, `wallpaperDim 0..90%`, авто-акцент из обоев).
- **Эффекты поверх окна (пропускают клики):** `Матрица`, `Сакура`, `Снег`, `Искры`, стили фона (`flat`, `glow`, `aurora`, `grid`), живое свечение и свет за курсором.
- **Шрифты в RAM:** встроенные пресеты + загрузка собственного `.ttf` (применяется после перезапуска).
- **Скрытие лишнего без перезапуска:** `Nitro`, `Магазин`, `Задания`, `«Друзья»`, `«Активные контакты»`, `«Запросы общения»`, `«Подарки»` в чате.
- **Вкладка «Плагины» (новое в v1.1.0):** инструменты чата (**F9**, `wl-clipboard`), ручная история версий по ссылке на сообщение, режим чтения (**F10**), изолированные виджеты и шаблоны ответов на **Lua 5.4**.
- **Расписание день / ночь** и **3 слота сохранённых профилей**.
- **Подписанный релиз (новое в v1.1.0):** проверка **Ed25519**-подписи архива и файлов релиза, обновлённое закрытое ядро.
- **Файлы Discord не изменяются** (`integrity.json` остаётся нетронутым).

### Classic Launcher (`discord-by-wess-classic-v1.0.0.tar.gz`)
- **Вкладка `by wess_on` внутри Настроек Discord** (9 разделов: `Стиль`, `Фон`, `Эффекты`, `Профиль`, `Аватары`, `Авто`, `Лишнее`, `Плагины`, `Ещё`), резервный вход `Ctrl+Shift+L`.
- **Готовые стили, акценты, обои, шрифты, частицы, рамки аватарок, темы для отдельных серверов и ЛС, расписание день/ночь и локальные плагины.**
- **Блокировка телеметрии** (`science`, `metrics`, Sentry) на уровне страницы и сети.
- **Подключение через `--remote-debugging-pipe`** — открытого порта отладки нет.
- **Неотключаемая авторская метка `by wess · creator wess_on`** справа сверху (в одном стиле с Phoenix).

---

## Установка Classic для Windows и Linux
- **Для Windows (один файл `.exe`):** скачайте **`First-Phoenix-Classic.exe`** из [релиза v1.0.0](https://github.com/wess-on/First-Phoenix/releases/tag/v1.0.0), полностью закройте Discord и просто запустите его (файлы распакуются автоматически в `%LOCALAPPDATA%\First-Phoenix-Classic\`). Требуется установленный **Node.js 22+**.
- **Для Windows (архив `.zip`):** альтернативный вариант — `discord-by-wess-classic-v1.0.0-windows.zip` (распаковать в папку и запустить `First-Phoenix-Classic.exe` или `run-windows.bat`).
- **Для Linux:** скачайте `discord-by-wess-classic-v1.0.0.tar.gz`:

```bash
mkdir -p first-phoenix-classic
tar -xzf discord-by-wess-classic-v1.0.0.tar.gz -C first-phoenix-classic
cd first-phoenix-classic
npm install       # один раз (для заставки запуска)
npm run discord   # перед запуском полностью закройте Discord (включая трей)
```

---

## Состав репозитория

В репозитории опубликована открытая часть исходников **First Phoenix** (интерфейс, патчи тем/шрифтов, обои, Lua-плагины, инструменты чата, лаунчеры и Classic-версия), а закрытое ядро поставляется в виде предсобранного архива `phoenix/native/core/libwess_core.a` с проверкой `core/SHA256SUMS`.

- `android/launcher/` — приложение для Android, эталонные хеши и скрипт сборки.
- `tools/phoenix-launcher.py`, `tools/phoenix_checks.py`, `tools/launcher-ui/` — окно Linux и диагностика.
- `phoenix/native/` — открытые модули C++20 (`elf_scanner`, `theme_patcher`, `theme_presets`, `font_patcher`, `wallpaper`, `plugins`, `chat_tools`, `message_log`, `message_rpc.mjs`, `wayland_ui`, `loader`, `CMakeLists.txt`).
- `phoenix/native/core/` — закрытое статическое ядро (`libwess_core.a`), `SHA256SUMS` и публичный ключ Ed25519 `public.pem`.
- `phoenix/plugins/` — встроенные виджеты и шаблоны ответов на Lua 5.4.
- `launcher/`, `src/`, `plugins/`, `themes/`, `config.json` — открытые исходники Classic (Electron).
- `tools/` — скрипты запуска, смены тем, ярлыка и тесты RPC.
- `docs/` — руководства ([PHOENIX-PUBLIC.md](docs/PHOENIX-PUBLIC.md), [PHOENIX-PLUGINS.md](docs/PHOENIX-PLUGINS.md), [PLUGINS.md](docs/PLUGINS.md)).

> Приватные исходники ядра и закрытый ключ подписи не публикуются. Для полной Ed25519-проверки всех файлов скачайте подписанный архив релиза [v1.1.0](https://github.com/wess-on/First-Phoenix/releases/tag/v1.1.0).

## Обратная связь

Если проверили мод на другой системе, напишите [wess_on в Discord](https://discord.com/users/1378771734273982554). Укажите ОС, версию клиента, окружение рабочего стола и что получилось. Уберите личные данные со скриншотов.



---

**by wess · creator wess_on** · [NOTICE.txt](NOTICE.txt)
