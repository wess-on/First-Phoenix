#!/usr/bin/env bash
set -euo pipefail

PRESET="${1:-}"
if [[ -z "$PRESET" ]]; then
    echo "Использование: $0 <sakura|matrix|cyberpunk|ocean|winter|sunset|crimson|clean|off>"
    exit 1
fi

case "$PRESET" in
    sakura|matrix|cyberpunk|ocean|winter|sunset|crimson|clean|off|default|none) ;;
    *)
        echo "Ошибка: недопустимый пресет '$PRESET'" >&2
        echo "Допустимые значения: sakura|matrix|cyberpunk|ocean|winter|sunset|crimson|clean|off" >&2
        exit 1
        ;;
esac

CFG_DIR="${XDG_CONFIG_HOME:-$HOME/.config}/lss-ds"
CFG_FILE="$CFG_DIR/phoenix-native.json"
mkdir -p "$CFG_DIR"

ENABLED="true"
if [[ "$PRESET" == "off" || "$PRESET" == "default" || "$PRESET" == "none" ]]; then
    ENABLED="false"
fi

TMP="$(mktemp "$CFG_DIR/phoenix-native.json.tmp.XXXXXX")"
trap 'rm -f -- "$TMP"' EXIT
chmod 600 "$TMP"
cat > "$TMP" <<EOF
{
  "enabled": $ENABLED,
  "preset": "$PRESET",
  "tokens": {}
}
EOF
mv -f -- "$TMP" "$CFG_FILE"
trap - EXIT
echo "Применён пресет: $PRESET ($CFG_FILE)"
