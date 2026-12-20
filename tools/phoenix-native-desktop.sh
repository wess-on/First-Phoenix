#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
APP_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
DESKTOP_FILE="$APP_DIR/discord-phoenix-wess.desktop"
mkdir -p "$APP_DIR"

ICON_PATH="discord"
if [[ -f "$ROOT/launcher-data/icons/sakura.png" ]]; then
    ICON_PATH="$ROOT/launcher-data/icons/sakura.png"
fi

case "$ROOT$ICON_PATH" in
    *$'\n'*|*$'\r'*|*'%'*|*'`'*|*'$'*|*'\\'*|*'"'*)
        echo "Ошибка: путь содержит недопустимые спецсимволы для .desktop-файла" >&2
        exit 1
        ;;
esac

cat > "$DESKTOP_FILE" <<EOF
[Desktop Entry]
Name=Discord (by wess)
Comment=Discord Phoenix with native C++20 customization
Exec=/usr/bin/bash "$ROOT/tools/phoenix-native.sh"
Icon=$ICON_PATH
Terminal=false
Type=Application
Categories=Network;InstantMessaging;Chat;
StartupWMClass=discord
EOF

chmod 755 "$DESKTOP_FILE"
echo "Ярлык установлен: $DESKTOP_FILE"
