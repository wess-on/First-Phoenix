# Discord Phoenix · by wess_on

Сборка для Linux x86-64 с Wayland. Ориентир совместимости — Discord Phoenix 2.0.101989.
Мод загружается в процесс через LD_PRELOAD. Обновления Discord могут нарушить совместимость.
Архив включает исходники интерфейса, тем, плагинов и запуска, а также закрытое статическое ядро
`phoenix/native/core/libwess_core.a` для интеграции с GPUI, эффектов и авторской метки.
Для работы используйте совместимую версию libstdc++ и заголовки из того же архива.

При обычном запуске лаунчер проверяет подпись списка файлов и их контрольные суммы,
затем загружает готовый модуль. Нужны OpenSSL (`libcrypto`, Ed25519), GNU `sha256sum`, Node.js 22+,
npm, Wayland, Cairo, libjpeg, libpng, Lua 5.4, GLib, GIO и PangoCairo.
Для сборки из исходников нужны также CMake, Ninja, компилятор C++20, pkg-config и заголовки.
Режим `WESS_REBUILD=1` запускает локальную сборку без проверки авторства на один запуск.
Следующий обычный запуск снова использует подписанную версию.

Перед распаковкой сверьте SHA-256 файла публичного ключа с отпечатком из доверенного
источника автора и проверьте подпись архива из каталога загрузки.

```sh
sha256sum phoenix-release-public.pem
openssl pkeyutl -verify -pubin -inkey phoenix-release-public.pem -rawin -in phoenix-linux-x86_64.tar.gz -sigfile phoenix-linux-x86_64.tar.gz.sig
```

Инструменты буфера используют wl-clipboard. Для запуска закройте Discord и выполните
`npm run phoenix:native`. Для пересборки используйте `WESS_REBUILD=1 npm run phoenix:native`.
Панель открывается по F8. Для запуска без плагинов задайте `WESS_PLUGINS_OFF=1`.

Модуль истории содержит экспериментальную интеграцию Discord RPC для выбранного канала.
При её запуске запрашиваются разрешения rpc и messages.read через OAuth,
а код авторизации обменивается через discord.com. Доступность зависит от Discord.
Проверить сборку без запуска клиента можно командами

```sh
cmake -S phoenix/native -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DWESS_PLUGIN_TESTS=ON
cmake --build build
ctest --test-dir build --output-on-failure
node --test tools/tests/phoenix-rpc-test.mjs
```
