# Первый Феникс · by wess_on

Кастомизация официального клиента Discord **для людей без подписки Nitro** — собственные темы, обои, шрифты, эффекты и чистый интерфейс **без изменения файлов Discord на диске** и без обхода платных функций магазина.

Доступны две версии:
- **Discord Phoenix (Linux x86-64, Wayland)** — нативный C++20 `LD_PRELOAD` модуль (`libwess_phoenix_native.so`) с встроенной вкладкой **`by wess_on`** прямо внутри Настроек Discord.
- **Discord Classic (Windows / Linux, Electron)** — готовый лаунчер с подключением через `--remote-debugging-pipe` (без открытого порта), встроенной вкладкой **`by wess_on`** и защитой от телеметрии.

> **by wess · creator wess_on**
> В этом репозитории публикуются только готовые сборки в разделе **[Releases](https://github.com/wess-on/First-Phoenix/releases)**, без исходного кода.

---

## Скриншоты

### Discord Phoenix (нативный мод-лоадер, вкладка `by wess_on` в Настройках)
![Discord Phoenix — Настройки by wess_on](screenshots/phoenix-settings.png)

### Discord Classic (Electron-лаунчер, вкладка `by wess_on` в Настройках)
![Discord Classic — Настройки by wess_on](screenshots/classic-settings.png)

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

> Интеграция музыки (MPRIS) намеренно исключена из публичного релиза в обеих версиях.

---

## Установка

### 1. Discord Phoenix (Linux x86-64, Wayland)
Скачайте `discord-by-wess-phoenix-linux-x86_64.tar.gz` со страницы **[Releases](https://github.com/wess-on/First-Phoenix/releases)**:

```bash
mkdir -p ~/discord-by-wess-phoenix
tar -xzf discord-by-wess-phoenix-linux-x86_64.tar.gz -C ~/discord-by-wess-phoenix
cd ~/discord-by-wess-phoenix
./run-phoenix.sh
```

Дополнительно:
- `./install-desktop.sh` — добавить ярлык **Discord (by wess)** в меню приложений.
- `./set-theme.sh sakura` — быстро переключить пресет из терминала.
- `WESS_NATIVE_TAB=0 ./run-phoenix.sh` — аварийный запуск только с резервной пилюлей / `F8`.
- `DISCORD_PHOENIX_BIN=/путь/к/discord-phoenix ./run-phoenix.sh` — если клиент установлен в нестандартный каталог.

**Зависимости:** `wayland-client`, `cairo`, `libjpeg-turbo`, `libpng` (опционально `zenity` для выбора файлов). Проверено на **Arch Linux / Hyprland**, Discord Phoenix `2.0.101989`.

### 2. Discord Classic (Windows / Linux)
Скачайте `discord-by-wess-classic-v1.0.0.tar.gz` со страницы **[Releases](https://github.com/wess-on/First-Phoenix/releases)**:

```bash
mkdir -p discord-by-wess-classic
tar -xzf discord-by-wess-classic-v1.0.0.tar.gz -C discord-by-wess-classic
cd discord-by-wess-classic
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
