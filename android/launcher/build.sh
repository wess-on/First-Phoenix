#!/usr/bin/env bash
set -euo pipefail
umask 077
cd "$(dirname "$0")/../.."
sdk=${ANDROID_HOME:-${ANDROID_SDK_ROOT:-$HOME/Android/Sdk}}
bt=$sdk/build-tools/36.0.0
jar=$sdk/platforms/android-36/android.jar
src=android/launcher
out=dist/launcher
keys=dist/launcher-signing
mkdir -p "$out" "$keys"
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
mkdir -p "$tmp"/{classes,dex,res/drawable-nodpi}
rsvg-convert -w 2200 tools/launcher-ui/dusk.svg -o "$tmp/res/drawable-nodpi/dusk.png"
rsvg-convert -w 128 tools/launcher-ui/mark.svg -o "$tmp/res/drawable-nodpi/mark.png"
cp -r "$src/res/." "$tmp/res/"
"$bt/aapt2" compile --dir "$tmp/res" -o "$tmp/res.zip"
"$bt/aapt2" link -I "$jar" --manifest "$src/AndroidManifest.xml" -A "$src/assets" --java "$tmp" -o "$tmp/raw.apk" "$tmp/res.zip"
javac --release 11 -classpath "$jar" -d "$tmp/classes" "$tmp/dev/wess/phoenix/launcher/R.java" "$src"/*.java
"$bt/d8" --min-api 28 --lib "$jar" --output "$tmp/dex" "$tmp"/classes/dev/wess/phoenix/launcher/*.class
(cd "$tmp/dex" && jar uf0 ../raw.apk classes.dex)
"$bt/zipalign" -f -P 16 4 "$tmp/raw.apk" "$tmp/aligned.apk"
if [[ ! -e $keys/launcher.p12 && ! -e $keys/local.pass ]]; then
    openssl rand -hex 24 > "$keys/local.pass"
    keytool -genkeypair -alias launcher -keyalg RSA -keysize 3072 -validity 10000 \
        -keystore "$keys/launcher.p12" -storepass:file "$keys/local.pass" -dname 'CN=First Phoenix Launcher'
fi
"$bt/apksigner" sign --ks "$keys/launcher.p12" --ks-pass "file:$keys/local.pass" \
    --v4-signing-enabled false --out "$tmp/First-Phoenix.apk" "$tmp/aligned.apk"
"$bt/apksigner" verify "$tmp/First-Phoenix.apk"
"$bt/zipalign" -c -P 16 4 "$tmp/First-Phoenix.apk"
mv "$tmp/First-Phoenix.apk" "$out/"
(cd "$out" && sha256sum First-Phoenix.apk | tee First-Phoenix.apk.sha256)
