# First Phoenix · by wess_on

Кастомизация официального клиента Discord **для людей без подписки Nitro** — собственные темы, обои, шрифты, эффекты и чистый интерфейс **без изменения файлов Discord на диске** и без обхода платных функций магазина.

[![Скачать v1.0.0](https://img.shields.io/badge/Download-v1.0.0-2ea44f?style=for-the-badge&logo=github&logoColor=white)](https://github.com/wess-on/First-Phoenix/releases/latest)
[![Написать в Discord](https://img.shields.io/badge/Discord-Написать%20wess__on-5865F2?style=for-the-badge&logo=discord&logoColor=white)](https://discord.com/users/1378771734273982554)
[![Платформа](https://img.shields.io/badge/Tested%20on-Arch%20Linux%20%7C%20Hyprland-1793D1?style=for-the-badge&logo=archlinux&logoColor=white)](#совместимость-и-обратная-связь)

Доступны две версии:
- **Discord Phoenix (Linux x86-64, Wayland)** — нативный C++20 `LD_PRELOAD` модуль (`libwess_phoenix_native.so`) с встроенной вкладкой **`by wess_on`** прямо внутри Настроек Discord.
- **Discord Classic (Windows / Linux, Electron)** — готовый лаунчер с подключением через `--remote-debugging-pipe` (без открытого порта), встроенной вкладкой **`by wess_on`** и защитой от телеметрии.

---

## Скриншоты

### Discord Phoenix (нативный мод-лоадер, вкладка `by wess_on` в Настройках)
![Discord Phoenix — Настройки by wess_on](screenshots/phoenix-settings.png)

### Discord Classic (Electron-лаунчер, вкладка `by wess_on` в Настройках)
![Discord Classic — Настройки by wess_on](screenshots/classic-settings.png)

---

## Языки и состав проекта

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

---

## Совместимость и обратная связь

| Система / окружение | Статус | Комментарий |
|---|---|---|
| **Arch Linux + Hyprland (Wayland)** | ✅ **Проверено** | AMD Radeon RX 6700 XT, Discord Phoenix `2.0.101989` и Classic `1.0.176` |
| **Другие дистрибутивы Linux** (Ubuntu, Debian, Fedora, Mint, NixOS и др.) | ❓ **Неизвестно** | Не проверялось |
| **Другие оболочки / композиторы** (GNOME, KDE Plasma, Sway, X11 и др.) | ❓ **Неизвестно** | Не проверялось |
| **Windows 10** *(только Classic)* | ⚠️ **Устарело / неизвестно** | Раньше запускалось на Windows 10; последние правки Windows-файлов (`showwin.ps1`, `icons.ps1`, `install.js`) датированы **3 ноября 2026**. Текущая работоспособность после обновлений Discord не проверялась |

Если вы запустили **First Phoenix** на другом дистрибутиве Linux, другом окружении рабочего стола или Windows 10/11 — пожалуйста, напишите мне в Discord и укажите, на какой системе и оболочке работает (или какая проблема возникла):

[![Написать в Discord — wess_on](https://img.shields.io/badge/Discord-Написать%20автору%20(wess__on)-5865F2?style=for-the-badge&logo=discord&logoColor=white)](https://discord.com/users/1378771734273982554)

Это очень поможет проверить и улучшить совместимость с другими системами.

---

## Возможности

### Phoenix Native (`discord-by-wess-phoenix-linux-x86_64.tar.gz`)
- **Встроенная вкладка `by wess_on` прямо в Настройках Discord:** 5 разделов (`Стиль | Фон | Эффекты | Лишнее | Ещё`), полноразмерная страница с полным скрытием родной правой вкладки (без просвечивания), прокрутка колёсиком, резервная плавающая пилюля и хоткей `F8` / `Ctrl+Shift+L`.
- **Темы на лету (в RAM):** 8 готовых стилей (`Sakura`, `Matrix`, `Cyberpunk`, `Ocean`, `Winter`, `Sunset`, `Crimson`, `Чистый`), 8 быстрых акцентов, насыщенность фона (`0..16`).
- **Настоящие обои и прозрачность:** загрузка локальных JPEG/PNG под полупрозрачные панели Discord (`panelAlpha 5..100%`, `wallpaperDim 0..90%`, авто-акцент из обоев).
- **Эффекты поверх окна (click-through, 0 мс задержки):** `Матрица`, `Сакура`, `Снег`, `Искры`, стили фона (`flat`, `glow`, `aurora`, `grid`), живое свечение и свет за курсором.
- **Шрифты в RAM:** встроенные пресеты + загрузка собственного `.ttf` (применяется после перезапуска).
- **Скрытие лишнего без перезапуска:** `Nitro`, `Магазин`, `Задания`, `«Друзья»`, `«Активные контакты»`, `«Запросы общения»`, `«Подарки»` в чате.
- **Расписание день / ночь** и **3 слота сохранённых профилей**.
- **Файлы Discord не изменяются** (`integrity.json` остаётся нетронутым).

### Classic Launcher (`discord-by-wess-classic-v1.0.0.tar.gz`)
- **Вкладка `by wess_on` внутри Настроек Discord** (9 разделов: `Стиль`, `Фон`, `Эффекты`, `Профиль`, `Аватары`, `Авто`, `Лишнее`, `Плагины`, `Ещё`), резервный вход `Ctrl+Shift+L`.
- **Готовые стили, акценты, обои, шрифты, частицы, рамки аватарок, темы для отдельных серверов и ЛС, расписание день/ночь и локальные плагины.**
- **Блокировка телеметрии** (`science`, `metrics`, Sentry) на уровне страницы и сети.
- **Подключение через `--remote-debugging-pipe`** — открытого порта отладки нет.
- **Неотключаемая авторская метка `by wess · creator wess_on`** справа сверху (в одном стиле с Phoenix).

---

## Установка

### 1. Discord Phoenix (Linux x86-64, Wayland)
Скачайте `discord-by-wess-phoenix-linux-x86_64.tar.gz` со страницы **[Releases](https://github.com/wess-on/First-Phoenix/releases)**:

```bash
mkdir -p ~/first-phoenix
tar -xzf discord-by-wess-phoenix-linux-x86_64.tar.gz -C ~/first-phoenix
cd ~/first-phoenix
./run-phoenix.sh
```

Дополнительно:
- `./install-desktop.sh` — добавить ярлык **Discord (by wess)** в меню приложений.
- `./set-theme.sh sakura` — быстро переключить пресет из терминала.
- `WESS_NATIVE_TAB=0 ./run-phoenix.sh` — аварийный запуск только с резервной пилюлей / `F8`.
- `DISCORD_PHOENIX_BIN=/путь/к/discord-phoenix ./run-phoenix.sh` — если клиент установлен в нестандартный каталог.

**Зависимости:** `wayland-client`, `cairo`, `libjpeg-turbo`, `libpng` (опционально `zenity` для выбора файлов).

### 2. Discord Classic (Windows / Linux)
- **Для Windows (один файл `.exe`):** скачайте **`First-Phoenix-Classic.exe`** со страницы **[Releases](https://github.com/wess-on/First-Phoenix/releases)**, полностью закройте Discord и просто запустите его (файлы распакуются автоматически в `%LOCALAPPDATA%\First-Phoenix-Classic\`). Требуется установленный **Node.js 22+**.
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

## Важно и безопасность
- Проект предоставляется «как есть» — использование на свой риск.
- Модификация официального клиента формально нарушает условия использования Discord.
- Токены, пароли и переписка **не читаются и не сохраняются**.
- Платные функции Discord (рамки/эффекты магазина, Nitro) **не обходятся**.
- Подробнее об авторских правах: см. [NOTICE.txt](NOTICE.txt).

> **by wess · creator wess_on**
