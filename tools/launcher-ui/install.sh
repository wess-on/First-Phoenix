#!/usr/bin/env bash
# Install only into the calling user's XDG data directory.
set -euo pipefail
cd "$(dirname "$0")"
data=${XDG_DATA_HOME:-"$HOME/.local/share"}
dest=$data/first-phoenix
desktop=$data/applications/dev.wess.phoenix.launcher.desktop
case "$data" in
    *$'\n'*|*$'\r'*|*'%'*|*'`'*|*'$'*|*'\'*|*'"'*) echo 'Недопустимый путь XDG_DATA_HOME' >&2; exit 1 ;;
esac
[[ "$data" = /* && ! -e "$dest" && ! -L "$dest" && ! -e "$desktop" && ! -L "$desktop" ]] || {
    echo 'Укажите абсолютный XDG_DATA_HOME. Установленные файлы First Phoenix не заменяются.' >&2
    exit 1
}
python3 - <<'PY'
import sys
if sys.version_info < (3, 11):
    sys.exit("Нужен Python 3.11+")
import gi
gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
from gi.repository import Adw
if not hasattr(Adw, "Breakpoint"):
    sys.exit("Нужен libadwaita 1.4+")
PY
sha256sum -c --quiet SHA256SUMS
mkdir -p "$data/applications"
mkdir "$dest"
cp -R tools android phoenix-linux-x86_64 "$dest/"
mkdir -p "$dest/dist/android"
(
    set -C
    cat > "$desktop" <<EOF
[Desktop Entry]
Type=Application
Name=First Phoenix
Comment=Лаунчер Discord Phoenix для Linux и Android
Exec=/usr/bin/bash "$dest/tools/phoenix-launcher.sh"
Icon=$dest/tools/launcher-ui/mark.svg
Terminal=false
Categories=Network;InstantMessaging;
StartupWMClass=dev.wess.phoenix.launcher
EOF
)
echo "First Phoenix установлен в $dest. Откройте его из меню приложений."
