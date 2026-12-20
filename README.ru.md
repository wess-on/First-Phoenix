![First Phoenix · Discord themes & effects · by wess_on](screenshots/first-phoenix.jpg)

[English](README.md) · **Русский**　 / 　[Последний релиз](https://github.com/wess-on/First-Phoenix/releases/latest)　 / 　[Discord · wess_on](https://discord.com/users/1378771734273982554)

# First Phoenix — темы для Discord Phoenix и Classic

Откройте **Настройки пользователя → by wess_on**, чтобы сменить обои, шрифт, цвета и эффекты Discord. Попробуйте «Сакуру» с падающими лепестками или выберите чистую тему и скройте ненужные панели. Оформление видно только вам. Подписка Nitro не требуется.

> First Phoenix — неофициальная модификация клиента. Её использование может нарушать условия Discord. Используйте на свой риск. Мод сохраняет файлы Discord на диске без изменений и не открывает платные функции.

## Какую версию скачать

Нужен установленный клиент Discord для компьютера. Перед запуском мода полностью закройте Discord, включая значок в трее.

| Клиент Discord | Система | Скачать |
|---|---|---|
| Phoenix · Rust / GPUI | Linux x86-64 · Wayland | [v1.1.0 Phoenix Native (.tar.gz)](https://github.com/wess-on/First-Phoenix/releases/download/v1.1.0/phoenix-linux-x86_64.tar.gz) · [`.sig`](https://github.com/wess-on/First-Phoenix/releases/download/v1.1.0/phoenix-linux-x86_64.tar.gz.sig) · [`.sha256`](https://github.com/wess-on/First-Phoenix/releases/download/v1.1.0/phoenix-linux-x86_64.tar.gz.sha256) · [`public.pem`](https://github.com/wess-on/First-Phoenix/releases/download/v1.1.0/phoenix-release-public.pem) |
| Classic · Electron | Linux | [v1.0.0 Classic (.tar.gz)](https://github.com/wess-on/First-Phoenix/releases/download/v1.0.0/discord-by-wess-classic-v1.0.0.tar.gz) |
| Classic · Electron | Windows · Node.js 22+ | [v1.0.0 Classic (.exe)](https://github.com/wess-on/First-Phoenix/releases/download/v1.0.0/First-Phoenix-Classic.exe) · [ZIP](https://github.com/wess-on/First-Phoenix/releases/download/v1.0.0/discord-by-wess-classic-v1.0.0-windows.zip) |

**Проверено на** Arch Linux + Hyprland · AMD Radeon RX 6700 XT · Phoenix `2.0.101989` / Classic `1.0.176`. Другие окружения Linux и актуальные сборки Windows пока не проверены.

## Как выглядят настройки

![Два сменяющихся скриншота настроек Phoenix и Classic](screenshots/settings.gif)

Скриншоты в полном размере · [Phoenix](screenshots/phoenix-settings.png) · [Classic](screenshots/classic-settings.png)

## Возможности

### Phoenix Native (`phoenix-linux-x86_64.tar.gz`, v1.1.0)
- **Встроенная вкладка `by wess_on` прямо в Настройках Discord:** 6 разделов (`Стиль | Фон | Эффекты | Лишнее | Ещё | Плагины`), полноразмерная страница с полным скрытием родной правой вкладки (без просвечивания), прокрутка колёсиком, резервная плавающая пилюля и хоткей `F8` / `Ctrl+Shift+L`.
- **Темы на лету (в RAM):** 8 готовых стилей (`Sakura`, `Matrix`, `Cyberpunk`, `Ocean`, `Winter`, `Sunset`, `Crimson`, `Чистый`), 8 быстрых акцентов, насыщенность фона (`0..16`).
- **Настоящие обои и прозрачность:** загрузка локальных JPEG/PNG под полупрозрачные панели Discord (`panelAlpha 5..100%`, `wallpaperDim 0..90%`, авто-акцент из обоев).
- **Эффекты поверх окна (пропускают клики):** `Матрица`, `Сакура`, `Снег`, `Искры`, стили фона (`flat`, `glow`, `aurora`, `grid`), живое свечение и свет за курсором.
- **Шрифты в RAM:** встроенные пресеты + загрузка собственного `.ttf` (применяется после перезапуска).
- **Скрытие лишнего без перезапуска:** `Nitro`, `Магазин`, `Задания`, `«Друзья»`, `«Активные контакты»`, `«Запросы общения»`, `«Подарки»` в чате.
- **Вкладка «Плагины» (новое в v1.1.0):** инструменты чата (**F9**, `wl-clipboard`), ручная история версий по ссылке на сообщение, режим чтения (**F10**), изолированные виджеты и шаблоны ответов на **Lua 5.4**.
- **Расписание день / ночь** и **3 слота сохранённых профилей**.
- **Подписанный защищённый релиз (новое в v1.1.0):**
  - проверка **Ed25519**-подписи `RELEASE.sha256` и всех файлов как в лаунчере, так и внутри закрытого ядра (`libcrypto`);
  - шифрование авторских меток **AES-256-GCM** (случайный ключ на каждую сборку, 4 доли ключа, AAD) и отдельная верхняя click-through поверхность метки (`0% CPU`, поверх панели и эффектов);
  - привязка смещений GPUI к токену целостности метки, склейка и сокрытие внутренних символов ядра (`ld -r` + `objcopy`), вшитый SHA-256 для `message_rpc.mjs`, `RELRO`/`BIND_NOW`/`-fstack-protector-strong`, запуск подпроцессов без shell (`g_spawn_sync`).
- **Файлы Discord не изменяются** (`integrity.json` остаётся нетронутым).

### Classic Launcher (`discord-by-wess-classic-v1.0.0.tar.gz`)
- **Вкладка `by wess_on` внутри Настроек Discord** (9 разделов: `Стиль`, `Фон`, `Эффекты`, `Профиль`, `Аватары`, `Авто`, `Лишнее`, `Плагины`, `Ещё`), резервный вход `Ctrl+Shift+L`.
- **Готовые стили, акценты, обои, шрифты, частицы, рамки аватарок, темы для отдельных серверов и ЛС, расписание день/ночь и локальные плагины.**
- **Блокировка телеметрии** (`science`, `metrics`, Sentry) на уровне страницы и сети.
- **Подключение через `--remote-debugging-pipe`** — открытого порта отладки нет.
- **Неотключаемая авторская метка `by wess · creator wess_on`** справа сверху (в одном стиле с Phoenix).

---

## Установка

### 1. Discord Phoenix (Linux x86-64, Wayland, v1.1.0)
Скачайте `phoenix-linux-x86_64.tar.gz`, `.sig` и `phoenix-release-public.pem` из таблицы выше.
Перед распаковкой сверьте SHA-256 публичного ключа (`ee72a47333e6395580f8441c62d00fe58aad4bef4b7e7631b0079c2fba1b7c0c`) и проверьте подпись:

```bash
sha256sum phoenix-release-public.pem
openssl pkeyutl -verify -pubin -inkey phoenix-release-public.pem -rawin \
  -in phoenix-linux-x86_64.tar.gz -sigfile phoenix-linux-x86_64.tar.gz.sig
tar -xzf phoenix-linux-x86_64.tar.gz
cd phoenix-linux-x86_64
npm run phoenix:native
```

Дополнительно:
- `npm run phoenix:native:desktop` — добавить ярлык **Discord (by wess)** в меню приложений.
- `npm run phoenix:native:set -- sakura` — быстро переключить пресет из терминала.
- `WESS_PLUGINS_OFF=1 npm run phoenix:native` — запуск без вкладки плагинов.
- `WESS_NATIVE_TAB=0 npm run phoenix:native` — аварийный запуск только с резервной пилюлей / `F8`.
- `WESS_REBUILD=1 npm run phoenix:native` — локальная пересборка открытых исходников против закрытого ядра на один запуск.
- `DISCORD_PHOENIX_BIN=/путь/к/discord-phoenix npm run phoenix:native` — если клиент установлен в нестандартный каталог.

**Зависимости:** `openssl` (`libcrypto`, Ed25519), GNU `sha256sum`, `node` 22+, `npm`, `wayland-client`, `cairo`, `libjpeg`, `libpng`, `lua5.4`, `glib-2.0`, `gio-2.0`, `pangocairo` (опционально `wl-clipboard` для инструментов чата и `zenity` для выбора файлов).

### 2. Discord Classic (Windows / Linux)
- **Для Windows (один файл `.exe`):** скачайте **`First-Phoenix-Classic.exe`** по ссылке в таблице выше, полностью закройте Discord и просто запустите его (файлы распакуются автоматически в `%LOCALAPPDATA%\First-Phoenix-Classic\`). Требуется установленный **Node.js 22+**.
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

## Обратная связь

Если проверили мод на другой системе, напишите [wess_on в Discord](https://discord.com/users/1378771734273982554). Укажите ОС, версию клиента, окружение рабочего стола и что получилось. Уберите личные данные со скриншотов.

<details>
<summary>Языки и состав проекта</summary>

![C++20](https://img.shields.io/badge/C%2B%2B20-51.7%25-00599C?style=flat-square&logo=cplusplus&logoColor=white)
![JavaScript](https://img.shields.io/badge/JavaScript-41.9%25-F7DF1E?style=flat-square&logo=javascript&logoColor=black)
![CSS](https://img.shields.io/badge/CSS-2.7%25-1572B6?style=flat-square&logo=css3&logoColor=white)
![PowerShell](https://img.shields.io/badge/PowerShell-2.3%25-5391FE?style=flat-square&logo=powershell&logoColor=white)
![HTML](https://img.shields.io/badge/HTML-1.2%25-E34F26?style=flat-square&logo=html5&logoColor=white)
![CMake](https://img.shields.io/badge/CMake-0.2%25-064F8C?style=flat-square&logo=cmake&logoColor=white)

| Язык | Доля | Объём | Назначение |
|---|---:|---:|---|
| **C++20** | `51.7%` `██████████░░░░░░░░░░` | `7 470` строк | Нативный модуль Phoenix (`libwess_phoenix_native.so`) |
| **JavaScript** | `41.9%` `████████░░░░░░░░░░░░` | `4 471` строка | Classic-лаунчер, интерфейс и плагины |
| **CSS** | `2.7%` `█░░░░░░░░░░░░░░░░░░░` | `367` строк | Темы оформления Classic |
| **PowerShell** | `2.3%` `█░░░░░░░░░░░░░░░░░░░` | `245` строк | Ярлыки и работа с окном на Windows |
| **HTML** | `1.2%` `░░░░░░░░░░░░░░░░░░░░` | `68` строк | Заставка запуска Classic |
| **CMake** | `0.2%` `░░░░░░░░░░░░░░░░░░░░` | `49` строк | Сборка Phoenix Native |

**По модулям:**
- **Phoenix Native:** `C++20` — `99.7%` (`7 470` строк), `CMake` — `0.3%` (`49` строк).
- **Classic Launcher:** `JavaScript` — `87.0%` (`4 471` строка), `CSS` — `5.6%`, `PowerShell` — `4.7%`, `HTML` — `2.6%`.

</details>

---

**by wess · creator wess_on** · [NOTICE.txt](NOTICE.txt)
