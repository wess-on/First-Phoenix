#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="$ROOT/phoenix/native/build"
SO_PATH="$BUILD_DIR/libwess_phoenix_native.so"

# В публичной копии упаковщик фиксирует отпечаток ключа релизов.
SHA256SUM_BIN=/usr/bin/sha256sum
OPENSSL_BIN=/usr/bin/openssl
FIND_BIN=/usr/bin/find
SORT_BIN=/usr/bin/sort
CUT_BIN=/usr/bin/cut
AWK_BIN=/usr/bin/awk
CMP_BIN=/usr/bin/cmp

RELEASE_KEY_SHA256=""
RPC_SHA256=""
if [[ -n "$RELEASE_KEY_SHA256" && "${WESS_REBUILD:-0}" != 1 ]]; then
    SO_PATH="$ROOT/phoenix/native/core/libwess_phoenix_native.so"
    (
        cd "$ROOT"
        key=phoenix/native/core/public.pem
        [[ ! -L RELEASE.sha256 && ! -L RELEASE.sig && ! -L "$key" && ! -L "$SO_PATH" ]] || {
            echo 'Ошибка: обнаружена символическая ссылка в защищённых файлах релиза' >&2
            exit 1
        }
        [[ -z "$("$FIND_BIN" phoenix/native/core -type l -print -quit)" ]] || {
            echo 'Ошибка: обнаружена символическая ссылка в phoenix/native/core' >&2
            exit 1
        }
        printf '%s  %s\n' "$RELEASE_KEY_SHA256" "$key" | "$SHA256SUM_BIN" --check --strict --status -
        "$OPENSSL_BIN" pkeyutl -verify -pubin -inkey "$key" -rawin \
            -in RELEASE.sha256 -sigfile RELEASE.sig >/dev/null
        "$SHA256SUM_BIN" --check --strict --quiet RELEASE.sha256
        # Запрещаем лишние/подменённые файлы в дереве релиза (игнорируем только локальный каталог пересборки).
        manifest_list=$("$AWK_BIN" '{print $2}' RELEASE.sha256 | LC_ALL=C "$SORT_BIN")
        actual_list=$("$FIND_BIN" . -path ./phoenix/native/build -prune -o \
            -type f ! -name RELEASE.sha256 ! -name RELEASE.sig -print | LC_ALL=C "$SORT_BIN")
        "$CMP_BIN" -s <(printf '%s\n' "$manifest_list") <(printf '%s\n' "$actual_list") || {
            echo 'Ошибка: обнаружены посторонние файлы в каталоге релиза' >&2
            exit 1
        }
    )
    RPC_SHA256=$("$AWK_BIN" '$2 == "./phoenix/native/message_rpc.mjs" {print $1}' "$ROOT/RELEASE.sha256")
    [[ "$RPC_SHA256" =~ ^[0-9a-f]{64}$ ]] || {
        echo 'Ошибка: не найден контрольный хэш message_rpc.mjs в RELEASE.sha256' >&2
        exit 1
    }
elif [[ ! -f "$SO_PATH" ]] || [[ "${WESS_REBUILD:-0}" == "1" ]]; then
    if [[ -n "$RELEASE_KEY_SHA256" ]]; then
        echo 'Запуск локальной сборки Phoenix без подтверждения авторства.' >&2
        (
            cd "$ROOT/phoenix/native"
            "$SHA256SUM_BIN" --check --strict --quiet core/SHA256SUMS
        )
    fi
    cmake -S "$ROOT/phoenix/native" -B "$BUILD_DIR" -G Ninja -DCMAKE_BUILD_TYPE=Release >/dev/null
    cmake --build "$BUILD_DIR" >/dev/null
fi

# Подхватываем обои из Classic по умолчанию, если пользователь не положил свои в ~/.config/lss-ds/
if [[ -z "${WESS_DEFAULT_WALLPAPER:-}" ]]; then
    for wp in "$ROOT/launcher-data/wallpaper.jpg" "$ROOT/launcher-data/wallpaper.png"; do
        if [[ -f "$wp" ]]; then
            export WESS_DEFAULT_WALLPAPER="$wp"
            break
        fi
    done
fi

# Ищем установленный бинарник Discord Phoenix
PHOENIX_BIN="${DISCORD_PHOENIX_BIN:-}"
if [[ -z "$PHOENIX_BIN" ]]; then
    for cand in \
        "$HOME/.config/discord/phoenix-"*/bin/discord-phoenix \
        "$HOME/.config/discordcanary/phoenix-"*/bin/discord-phoenix \
        "$HOME/.config/discordptb/phoenix-"*/bin/discord-phoenix; do
        if [[ -x "$cand" ]]; then
            PHOENIX_BIN="$cand"
            break
        fi
    done
fi

if [[ -z "$PHOENIX_BIN" || ! -f "$PHOENIX_BIN" || ! -x "$PHOENIX_BIN" ]]; then
    echo "Ошибка: не найден бинарник discord-phoenix. Задайте DISCORD_PHOENIX_BIN." >&2
    exit 1
fi
if [[ "$(basename -- "$PHOENIX_BIN")" != "discord-phoenix" ]]; then
    echo "Ошибка: DISCORD_PHOENIX_BIN должен указывать на discord-phoenix." >&2
    exit 1
fi

# Offer examples once. Never replace user scripts or restore deleted examples.
if [[ "${WESS_PLUGINS_OFF:-0}" != 1 ]]; then
    config="${WESS_NATIVE_CONFIG:-${XDG_CONFIG_HOME:-$HOME/.config}/lss-ds/phoenix-native.json}"
    plugins="$(dirname "$config")/phoenix-plugins"
    if [[ -L "$plugins" ]]; then
        echo "Ошибка: каталог плагинов не должен быть символической ссылкой." >&2
        exit 1
    fi
    if [[ ! -e "$plugins" ]] && mkdir -p "$plugins"; then
        for example in "$ROOT"/phoenix/plugins/*.lua; do
            cp -n "$example" "$plugins/" || echo "Не удалось скопировать $example" >&2
        done
    fi
    # Upgrade existing folders once, including installations with custom templates.
    if [[ -d "$plugins" && ! -L "$plugins" && ! -e "$plugins/.reply-v1" ]]; then
        if [[ -e "$plugins/reply.lua" || -L "$plugins/reply.lua" ]] || cp -n "$ROOT/phoenix/plugins/reply.lua" "$plugins/"; then
            mkdir "$plugins/.reply-v1" 2>/dev/null || true
        fi
    fi
    if [[ -d "$plugins" && ! -L "$plugins" && ! -e "$plugins/.timestamp-v1" ]]; then
        if [[ -e "$plugins/timestamp.lua" || -L "$plugins/timestamp.lua" ]] || cp -n "$ROOT/phoenix/plugins/timestamp.lua" "$plugins/"; then
            mkdir "$plugins/.timestamp-v1" 2>/dev/null || true
        fi
    fi
fi

export WESS_PHOENIX_RPC_MODULE="$ROOT/phoenix/native/message_rpc.mjs"
if [[ -n "$RPC_SHA256" ]]; then
    export WESS_PHOENIX_RPC_SHA256="$RPC_SHA256"
else
    unset WESS_PHOENIX_RPC_SHA256
fi
# Не наследуем сторонний LD_PRELOAD, чтобы нельзя было перехватить отрисовку авторской метки.
unset LD_LIBRARY_PATH
export LD_PRELOAD="$SO_PATH"
exec "$PHOENIX_BIN" "$@"
