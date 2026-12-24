#!/usr/bin/env bash
# Keep the signed public runtime unmodified in a separate directory.
set -euo pipefail
cd "$(dirname "$0")/.."
archive=dist/phoenix-linux-x86_64.tar.gz
key=dist/phoenix-release-public.pem
printf '%s  %s\n' ee72a47333e6395580f8441c62d00fe58aad4bef4b7e7631b0079c2fba1b7c0c "$key" | sha256sum --check --strict
openssl pkeyutl -verify -pubin -inkey "$key" -rawin -in "$archive" -sigfile "$archive.sig"
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
base=First-Phoenix-linux-x86_64
dest=$tmp/$base
mkdir -p "$dest/tools/launcher-ui" dist/launcher
cp tools/phoenix-launcher.{py,sh} tools/phoenix_checks.py "$dest/tools/"
cp tools/launcher-ui/{dusk.svg,mark.svg,style.css} "$dest/tools/launcher-ui/"
mkdir -p "$dest/android/launcher/assets"
cp android/launcher/assets/parity-v30.sha256 "$dest/android/launcher/assets/"
cp tools/launcher-ui/install.sh "$dest/"
cp docs/LAUNCHER.md "$dest/README.md"
tar -xzf "$archive" -C "$dest"
(
    cd "$dest"
    find . -type f ! -path ./SHA256SUMS -print0 | sort -z | xargs -0 sha256sum > SHA256SUMS
)
tar -C "$tmp" -czf "dist/launcher/$base.tar.gz" "$base"
(cd dist/launcher && sha256sum "$base.tar.gz" | tee "$base.tar.gz.sha256")
