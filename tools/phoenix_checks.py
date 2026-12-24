"""Read-only preflight checks shared by the GTK launcher and JSON CLI."""

from __future__ import annotations

import hashlib
import os
import platform
import re
import shutil
import socket
import subprocess
import tempfile
from dataclasses import asdict, dataclass
from pathlib import Path
from typing import Optional

LAUNCHER = Path(__file__).resolve().parents[1]
ROOT = LAUNCHER / "phoenix-linux-x86_64" if (LAUNCHER / "phoenix-linux-x86_64").is_dir() else LAUNCHER
NATIVE = ROOT / "phoenix/native"
ANDROID = LAUNCHER / "dist/android"
# The parity build uses D8 --min-api 33 even though Discord declares API 24.
MOD_API = 33
APK_NAMES = {
    "base.apk", "split_config.arm64_v8a.apk", "split_config.ru.apk",
    "split_config.xhdpi.apk", "split_krisp_native.apk",
    "split_krisp_native.config.arm64_v8a.apk",
}
# Public certificate digest pinned by the parity packaging script.
PARITY_CERT = "7b6506531613d474db899500b2d5fb42e6138caee70cf912d85dda9ead6c3ddf"
TESTED_CLIENTS = {"2.0.101989", "2.0.102170", "2.0.102204"}


@dataclass
class CheckItem:
    key: str
    title: str
    status: str
    detail: str
    hint: str = ""


def report(target, checks, meta, summary):
    failures = [item for item in checks if item.status == "fail"]
    warnings = [item for item in checks if item.status == "warn"]
    ready = not failures
    verdict = "Можно запускать" if target == "linux" else "Можно установить"
    if failures:
        verdict = "Нужна настройка"
        if failures[0].key == "device":
            verdict = "Нет подключения" if not meta["devices"] else "Проверьте устройство"
        elif failures[0].key in {"arch", "abi", "api", "os"}:
            verdict = "Несовместимо"
    elif meta.get("identical") and not warnings:
        verdict = "Установлено"
    elif warnings:
        verdict = "Есть замечания"
    passed = sum(c.status == "ok" for c in checks)
    return dict(target=target, ready=ready, verdict=verdict, recommended=ready and not warnings,
                score=round(100 * passed / len(checks)), passed=passed, summary=summary,
                blockers=[c.key for c in failures], checks=[asdict(c) for c in checks], meta=meta)


def run_cmd(args: list[str], timeout: float = 10.0, cwd: Optional[Path] = None) -> tuple[int, str, str]:
    try:
        proc = subprocess.run(
            args,
            cwd=str(cwd) if cwd else None,
            capture_output=True,
            text=True, errors="replace",
            timeout=timeout,
            check=False,
        )
        return proc.returncode, proc.stdout.strip(), proc.stderr.strip()
    except FileNotFoundError:
        return 127, "", f"Команда не найдена: {args[0]}"
    except subprocess.TimeoutExpired:
        return 124, "", f"Таймаут ({timeout:.0f} с)"
    except Exception as exc:  # pragma: no cover
        return 1, "", str(exc)


def read_os_release() -> dict[str, str]:
    data: dict[str, str] = {}
    for path in (Path("/etc/os-release"), Path("/usr/lib/os-release")):
        if path.is_file():
            try:
                for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
                    line = line.strip()
                    if not line or line.startswith("#") or "=" not in line:
                        continue
                    k, v = line.split("=", 1)
                    data[k] = v.strip().strip('"').strip("'")
                break
            except OSError:
                continue
    return data


def pkg_hint(os_info: dict[str, str], kind: str) -> str:
    distro = (os_info.get("ID", "") + " " + os_info.get("ID_LIKE", "")).lower()
    if kind == "linux_deps":
        if "arch" in distro or "manjaro" in distro or "cachyos" in distro:
            return "sudo pacman -S --needed cmake ninja gcc pkgconf wayland cairo libjpeg-turbo libpng lua glib2 pango json-c openssl"
        if "debian" in distro or "ubuntu" in distro:
            return "sudo apt install cmake ninja-build g++ pkg-config libwayland-dev libcairo2-dev libjpeg-dev libpng-dev liblua5.4-dev libglib2.0-dev libpango1.0-dev libjson-c-dev libssl-dev"
        if "fedora" in distro:
            return "sudo dnf install cmake ninja-build gcc-c++ pkgconf-pkg-config wayland-devel cairo-devel libjpeg-turbo-devel libpng-devel lua-devel glib2-devel pango-devel json-c-devel openssl-devel"
        return "Установите dev-пакеты: wayland-client, cairo, libjpeg, libpng, lua5.4, glib-2.0, gio-2.0, pangocairo, json-c >= 0.14, libcrypto"
    if kind == "adb":
        if "arch" in distro or "manjaro" in distro:
            return "sudo pacman -S --needed android-tools"
        if "debian" in distro or "ubuntu" in distro:
            return "sudo apt install adb"
        if "fedora" in distro:
            return "sudo dnf install android-tools"
        return "Установите Android Platform Tools (adb)."
    if kind == "helpers":
        if "arch" in distro or "manjaro" in distro:
            return "sudo pacman -S --needed zenity wl-clipboard fontconfig"
        if "debian" in distro or "ubuntu" in distro:
            return "sudo apt install zenity wl-clipboard fontconfig"
        return "Рекомендуются: zenity, wl-clipboard, fontconfig (fc-match)."
    return ""


def parse_version_tuple(text: str) -> tuple[int, ...]:
    nums = re.findall(r"\d+", text)
    return tuple(int(n) for n in nums) if nums else (0,)


def find_phoenix():
    override = os.getenv("DISCORD_PHOENIX_BIN")
    if override:
        path = Path(override).expanduser().absolute()
    else:
        candidates = [
            p for channel in ("discord", "discordcanary", "discordptb")
            for p in (Path.home() / ".config" / channel).glob("phoenix-*/bin/discord-phoenix")
            if p.is_file() and os.access(p, os.X_OK)
        ]
        if not candidates:
            return "", None
        path = max(candidates, key=lambda p: parse_version_tuple(p.parents[1].name))
    folder = path.parents[1].name if len(path.parents) > 1 else ""
    return folder.removeprefix("phoenix-") if folder.startswith("phoenix-") else "", path


def wayland_check():
    display = os.environ.get("WAYLAND_DISPLAY", "wayland-0")
    runtime = os.environ.get("XDG_RUNTIME_DIR", "")
    if not os.path.isabs(display) and not runtime:
        return False, "Не задан XDG_RUNTIME_DIR"
    try:
        with socket.socket(socket.AF_UNIX) as sock:
            sock.settimeout(1)
            sock.connect(os.path.join(runtime, display))
        return True, f"Wayland · {display}"
    except OSError as exc:
        return False, f"{display} · {exc.strerror or exc}"


def elf_check(path, client=False):
    if not path or not path.is_file():
        return False, "Файл не найден"
    if client and (path.name != "discord-phoenix" or not os.access(path, os.X_OK)):
        return False, "Нужен исполняемый файл discord-phoenix"
    try:
        with path.open("rb") as stream:
            header = stream.read(64)
        if (len(header) != 64 or header[:6] != b"\x7fELF\x02\x01" or
                header[18:20] != b"\x3e\x00" or header[16:18] != b"\x03\x00"):
            return False, "Ожидается ELF x86-64 (PIE или shared object)"
        # Match the native launcher's environment. Never execute the inspected program.
        loader = "/lib64/ld-linux-x86-64.so.2"
        result = subprocess.run([loader, "--list", str(path)], capture_output=True,
                                text=True, errors="replace", timeout=5,
                                env={"LC_ALL": "C", "PATH": os.defpath})
        if result.returncode or "not found" in result.stdout or "=>" not in result.stdout:
            return False, (result.stderr.strip() or "Не удалось разрешить зависимости ELF")[:300]
        return True, "ELF x86-64 · библиотеки доступны"
    except (OSError, subprocess.TimeoutExpired) as exc:
        return False, str(exc)


def build_missing():
    missing = [t for t in ("cmake", "ninja", "c++", "cc", "pkg-config") if not shutil.which(t)]
    if not (NATIVE / "private/gpui_hook.cpp").is_file() and not (NATIVE / "core/libwess_core.a").is_file():
        missing.append("wess_core")
    if "pkg-config" not in missing:
        for module in ("wayland-client", "cairo", "libjpeg", "libpng", "lua5.4", "glib-2.0",
                       "gio-2.0", "pangocairo", "json-c >= 0.14", "libcrypto"):
            if run_cmd(["pkg-config", "--exists", module], timeout=3)[0]:
                missing.append(module)
    return missing


def check_linux_compatibility(os_info):
    checks = []

    def add(key, title, ok, detail, hint, optional=False):
        checks.append(CheckItem(key, title, "ok" if ok else "warn" if optional else "fail",
                                detail, "" if ok else hint))

    pretty = os_info.get("PRETTY_NAME", platform.system())
    arch = platform.machine()
    add("os", "Операционная система", platform.system() == "Linux", pretty, "Нужен Linux.")
    add("arch", "Процессор", arch.lower() in ("x86_64", "amd64"), arch, "Нужен x86-64.")
    wayland, detail = wayland_check()
    add("display", "Подключение к Wayland", wayland, detail, "Откройте лаунчер в рабочей сессии Wayland.")
    version, path = find_phoenix()
    valid, detail = elf_check(path, client=True)
    add("phoenix", "Discord Phoenix", valid, f"{version or 'Версия неизвестна'} · {detail}",
        "Проверьте путь DISCORD_PHOENIX_BIN или установите Discord Phoenix.")
    if valid and version not in TESTED_CLIENTS:
        add("version", "Версия клиента", False, "Эта версия ещё не проверена с модом.",
            "После обновления часть функций может быть недоступна.", optional=True)
    script = ROOT / "tools/phoenix-native.sh"
    add("launcher", "Сценарий запуска", script.is_file() and os.access(script, os.R_OK)
        and os.access("/usr/bin/bash", os.X_OK), "tools/phoenix-native.sh · Bash",
        "Восстановите скрипт запуска и /usr/bin/bash.")
    release = (ROOT / "RELEASE.sha256").is_file() and os.getenv("WESS_REBUILD") != "1"
    module = NATIVE / ("core" if release else "build") / "libwess_phoenix_native.so"
    missing = build_missing()
    needs_build = not release and (not module.is_file() or os.getenv("WESS_REBUILD") == "1")
    if release:
        rc, _, err = run_cmd(["/usr/bin/sha256sum", "--check", "--strict", "--quiet", "RELEASE.sha256"], cwd=ROOT)
        add("release", "Контрольные суммы релиза", rc == 0,
            "Файлы совпадают с манифестом" if rc == 0 else err[:200] or "Не удалось сверить файлы",
            "Распакуйте исходный релиз заново.")
    if not needs_build:
        valid, detail = elf_check(module)
        add("libs", "Модуль Phoenix", valid, detail, "Восстановите модуль или пересоберите его.")
    if needs_build or not release:
        add("build", "Инструменты сборки", not missing,
            "Нет компонентов · " + ", ".join(missing) if missing else
            "Автосборка при запуске" if needs_build else "C++20 · CMake · Ninja · pkg-config",
            pkg_hint(os_info, "linux_deps"), optional=not needs_build)
    _, node, _ = run_cmd(["node", "--version"], timeout=3)
    add("rpc", "Журнал через RPC", parse_version_tuple(node) >= (22,) and
        (NATIVE / "message_rpc.mjs").is_file(), node or "Node.js не найден",
        "Для RPC нужны Node.js 22+ и message_rpc.mjs.", optional=True)
    helpers = [t for t in ("zenity", "wl-paste", "fc-match", "timeout") if not shutil.which(t)]
    add("helpers", "Дополнительные утилиты", not helpers,
        "Нет утилит · " + ", ".join(helpers) if helpers else "Диалоги, буфер обмена и шрифты",
        pkg_hint(os_info, "helpers"), optional=True)
    meta = dict(os_pretty=pretty, arch=arch, session="Wayland" if wayland else "Недоступна",
                phoenix_version=version, phoenix_path=str(path or ""), can_build=not missing and not release,
                prebuilt_so=str(module) if module.is_file() else "", needs_build=needs_build)
    return report("linux", checks, meta, f"{pretty} · {arch} · {meta['session']}")


def find_latest_android_bundle():
    candidates = [p for p in ANDROID.glob("parity-v*") if re.fullmatch(r"parity-v\d+", p.name)
                  and (p / "dist/android/replace").is_dir()]
    if not candidates:
        return None
    directory = max(candidates, key=lambda p: parse_version_tuple(p.name))
    folder = directory / "dist/android/replace"
    files = sorted(folder.glob("*.apk"))
    size = sum(p.stat().st_size for p in files if p.is_file() and not p.is_symlink())
    return dict(name=directory.name, dir=str(directory), replace_dir=str(folder),
                apks=list(map(str, files)), apk_count=len(files), total_mb=round(size / 2**20, 1),
                total_bytes=size, manifest=str(directory / "apk-manifest.sha256"))


def read_manifest(manifest):
    expected = {}
    for line in manifest.read_text(encoding="utf-8").splitlines():
        match = re.fullmatch(r"([a-fA-F0-9]{64})\s+\*?dist/android/replace/([^/]+\.apk)", line)
        if not match or match[2] not in APK_NAMES or match[2] in expected:
            raise ValueError("Неверная или повторная запись в apk-manifest.sha256")
        expected[match[2]] = match[1].lower()
    if expected.keys() != APK_NAMES:
        raise ValueError("Манифест не покрывает все шесть APK")
    return expected


def verify_apk_manifest(bundle):
    folder = Path(bundle["replace_dir"])
    manifest = Path(bundle["manifest"])
    if folder.resolve() != folder or manifest.is_symlink():
        raise ValueError("Ссылки в пути к APK или манифесту")
    files = {folder / name for name in APK_NAMES}
    if set(folder.glob("*.apk")) != files or set(map(Path, bundle["apks"])) != files:
        raise ValueError("Ожидаются base.apk и пять частей parity без лишних файлов")
    expected = read_manifest(manifest)
    for path in files:
        if path.is_symlink() or not path.is_file():
            raise ValueError(f"Недопустимый файл {path.name}")
        with path.open("rb") as stream:
            digest = hashlib.file_digest(stream, "sha256").hexdigest()
        if digest != expected[path.name]:
            raise ValueError(f"SHA-256 не совпадает для {path.name}")
    return expected


def sdk_tool(name):
    if command := shutil.which(name):
        return command
    for root in (os.getenv("ANDROID_HOME"), os.getenv("ANDROID_SDK_ROOT"), Path.home() / "Android/Sdk"):
        if root:
            tools = (Path(root) / "build-tools").glob(f"*/{name}")
            for tool in sorted(tools, key=lambda p: parse_version_tuple(p.parent.name), reverse=True):
                if tool.is_file() and os.access(tool, os.X_OK):
                    return str(tool)
    raise ValueError(f"Не найден {name} из Android SDK Build Tools")


def signer(path):
    rc, out, err = run_cmd([sdk_tool("apksigner"), "verify", "--print-certs", str(path)], timeout=25)
    certs = re.findall(r"^Signer #\d+ certificate SHA-256 digest: ([0-9a-fA-F]{64})$", out, re.M)
    if rc or len(certs) != 1:
        raise ValueError(f"Подпись {path.name} не проверена. {err[:160]}")
    return certs[0].lower()


def inspect_bundle(bundle):
    aapt = sdk_tool("aapt2")
    minimum = MOD_API
    codes = set()
    for path in map(Path, bundle["apks"]):
        rc, out, err = run_cmd([aapt, "dump", "badging", str(path)])
        package = re.search(r"^package: (.*)$", out, re.M)
        if rc or not package:
            raise ValueError(f"Не прочитан {path.name}. {err[:100]}")
        attrs = dict(re.findall(r"(\w+)='([^']*)'", package[1]))
        split = "" if path.name == "base.apk" else path.stem.removeprefix("split_")
        if attrs.get("name") != "com.discord" or attrs.get("split", "") != split:
            raise ValueError(f"Неверный пакет или split в {path.name}")
        codes.add(int(attrs.get("versionCode", "")))
        if sdk := re.search(r"^(?:minSdkVersion|sdkVersion):'(\d+)'", out, re.M):
            minimum = max(minimum, int(sdk[1]))
        if split.endswith("arm64_v8a") and "native-code: 'arm64-v8a'" not in out:
            raise ValueError(f"Нет ARM64 в {path.name}")
        if signer(path) != PARITY_CERT:
            raise ValueError(f"Другой сертификат в {path.name}")
    if len(codes) != 1:
        raise ValueError("В комплекте разные версии Discord")
    bundle.update(version_code=codes.pop(), min_api=minimum)


def adb_devices():
    rc, out, err = run_cmd(["adb", "devices", "-l"], timeout=8)
    if rc or "List of devices attached" not in out:
        raise ValueError(err.splitlines()[-1] if err else "Сервер ADB не ответил")
    devices = []
    for line in out.split("List of devices attached", 1)[1].splitlines():
        parts = line.split()
        if len(parts) < 2 or line.startswith("*"):
            continue
        props = dict(t.split(":", 1) for t in parts[2:] if ":" in t)
        devices.append(dict(serial=parts[0], state=parts[1], model=props.get("model", parts[0]),
                            transport_id=props.get("transport_id"), device=props.get("device", "")))
    return devices


def shell(serial, command, timeout=7):
    rc, out, err = run_cmd(["adb", "-s", serial, "shell", command], timeout)
    if rc:
        raise ValueError(err or out or "ADB потерял связь с устройством")
    return out


def device_info(serial):
    props = shell(serial, "getprop ro.product.model; getprop ro.build.version.release; "
                          "getprop ro.build.version.sdk; getprop ro.product.cpu.abilist; "
                          "getprop ro.product.cpu.abi").splitlines()
    if len(props) != 5 or not props[2].isdigit():
        raise ValueError("Не удалось прочитать параметры Android")
    return dict(model=props[0], android_release=props[1], sdk=int(props[2]),
                abilist=props[3] or props[4], abi=props[4])


def check_installed(serial, bundle):
    listing = shell(serial, "pm list packages --show-versioncode -u com.discord")
    match = re.search(r"^package:com\.discord\s+versionCode:(\d+)\s*$", listing, re.M)
    if not match:
        if any(not re.fullmatch(r"package:[\w.]+\s+versionCode:\d+", line) or line.split()[0] == "package:com.discord"
               for line in listing.splitlines()):
            raise ValueError("ADB не смог определить версию Discord")
        return False, "Discord не установлен"
    version = int(match[1])
    if version > bundle["version_code"]:
        raise ValueError(f"Уже установлена более новая версия Discord ({version})")
    paths = shell(serial, "pm path com.discord").splitlines()
    paths = [line.removeprefix("package:") for line in paths]
    if not paths or any(not re.fullmatch(r"/data/app/[\w./=~+-]+\.apk", p) for p in paths):
        raise ValueError("Не удалось определить пути к установленным APK")
    base = next((p for p in paths if p.endswith("/base.apk")), None)
    if not base:
        raise ValueError("Не найден установленный base.apk")
    sums = shell(serial, "sha256sum " + " ".join(paths), timeout=35)
    installed = {Path(p).name: h for h, p in re.findall(r"^([a-f0-9]{64})\s+(.+)$", sums, re.M)}
    if len(installed) != len(paths):
        raise ValueError("Не удалось проверить все установленные APK")
    if installed == bundle["hashes"]:
        return True, "Установлена эта сборка · совпали все 6 APK"
    if bundle.get("reference_only"):
        return False, "Установленный комплект отличается от parity-v30"
    if installed.get("base.apk") != bundle["hashes"]["base.apk"]:
        # Only the public application package is needed, never the app's account data.
        with tempfile.TemporaryDirectory(prefix="phoenix-cert-") as tmp:
            local = Path(tmp) / "base.apk"
            rc, _, err = run_cmd(["adb", "-s", serial, "pull", base, str(local)], timeout=60)
            if rc:
                raise ValueError(f"Не удалось прочитать подпись Discord. {err[:120]}")
            if signer(local) != PARITY_CERT:
                raise ValueError("У Discord другая подпись. Обновление поверх него невозможно.")
    return False, f"Discord {version} · сертификат совпадает"


def check_android_compatibility(os_info, serial=None):
    checks = []
    devices = []
    meta = dict(has_adb=bool(shutil.which("adb")), devices=devices, selected_device="",
                bundle=None, identical=False)
    try:
        devices.extend(adb_devices())
        checks.append(CheckItem("adb", "Сервер ADB", "ok", f"Устройств в списке · {len(devices)}"))
    except ValueError as exc:
        hint = "Проверьте доступ к серверу ADB." if meta["has_adb"] else pkg_hint(os_info, "adb")
        checks.append(CheckItem("adb", "Сервер ADB", "fail", str(exc), hint))
    dev = None
    if not serial and len(devices) == 1:
        serial = devices[0]["serial"]
    matches = [d for d in devices if d["serial"] == serial]
    if len(matches) == 1:
        dev = matches[0]
    if not dev or dev["state"] != "device":
        detail, hint = "Устройство не подключено", "Подключите устройство и включите отладку по USB."
        if dev:
            detail = f"{dev['model']} · {dev['state']}"
            hint = ("Подтвердите отладку на разблокированном устройстве." if dev["state"] == "unauthorized"
                    else "Проверьте доступ к устройству и переподключите его.")
        elif devices:
            detail = "Устройство отключено" if serial else "Подключено несколько устройств"
            hint = "Выберите устройство на вкладке Android."
        checks.append(CheckItem("device", "Устройство", "fail", detail, hint))
    else:
        try:
            dev.update(device_info(serial))
            meta.update(selected_device=serial, device=dev)
            checks.append(CheckItem("device", "Устройство", "ok", f"{dev['model']} · {serial}"))
        except ValueError as exc:
            checks.append(CheckItem("device", "Устройство", "fail", str(exc), "Повторите подключение."))

    bundle = None
    try:
        meta["bundle"] = bundle = find_latest_android_bundle()
        if bundle:
            bundle["hashes"] = verify_apk_manifest(bundle)
            checks.append(CheckItem("manifest", "Целостность APK", "ok",
                                    f"{bundle['name']} · 6 из 6 SHA-256 · {bundle['total_mb']} МБ"))
            inspect_bundle(bundle)
            checks.append(CheckItem("bundle", "Пакет и подписи", "ok",
                                    f"com.discord {bundle['version_code']} · 6 подписей подтверждены"))
        else:
            reference = LAUNCHER / "android/launcher/assets/parity-v30.sha256"
            meta["bundle"] = bundle = dict(name="parity-v30", reference_only=True,
                hashes=read_manifest(reference), min_api=MOD_API, version_code=359024, total_bytes=0)
            checks.append(CheckItem("manifest", "Эталон parity-v30", "ok", "Список SHA-256 для проверки на устройстве"))
    except (OSError, ValueError) as exc:
        key = "bundle" if bundle and bundle.get("hashes") else "manifest"
        checks.append(CheckItem(key, "Проверка APK", "fail", str(exc),
                                "Проверьте комплект parity, Java и Android SDK Build Tools."))
        bundle = None

    if meta["selected_device"]:
        minimum = bundle["min_api"] if bundle else MOD_API
        api_ok = dev["sdk"] >= minimum
        arm = "arm64-v8a" in dev["abilist"].split(",")
        checks.extend([
            CheckItem("api", "Версия Android", "ok" if api_ok else "fail",
                      f"Android {dev['android_release']} · API {dev['sdk']} · минимум {minimum}",
                      "" if api_ok else "Версия Android ниже требований мода."),
            CheckItem("abi", "Архитектура", "ok" if arm else "fail", dev["abilist"],
                      "" if arm else "Комплект требует поддержки arm64-v8a."),
        ])
        if bundle and api_ok and arm:
            try:
                identical, detail = check_installed(serial, bundle)
                meta["identical"] = identical
                checks.append(CheckItem("installed", "Установленный Discord", "ok", detail))
            except (OSError, ValueError) as exc:
                checks.append(CheckItem("installed", "Установленный Discord", "fail", str(exc),
                                        "Проверьте версию и ключ подписи. Лаунчер ничего не удаляет."))
        try:
            output = shell(serial, "df -k /data")
            free = int(output.splitlines()[-1].split()[3]) * 1024
            dev["free_mb"] = free // 2**20
            needed = 2 * bundle["total_bytes"] if bundle else 0
            status, hint = "ok", ""
            if free < 0:
                raise ValueError("Invalid size")
            if needed and not meta["identical"] and free < needed:
                status = "fail" if free < bundle["total_bytes"] else "warn"
                hint = f"Для установки с запасом желательно {needed // 2**20} МБ."
            checks.append(CheckItem("space", "Свободное место", status, f"{free / 2**30:.1f} ГБ на /data", hint))
        except (ValueError, IndexError):
            checks.append(CheckItem("space", "Свободное место", "warn" if meta["identical"] else "fail",
                                    "Не удалось прочитать размер /data", "Проверьте соединение ADB."))
    if bundle and bundle.get("reference_only") and not meta["identical"]:
        checks.append(CheckItem("bundle", "Файлы для установки", "fail",
                                "Нет локального комплекта APK",
                                f"Для установки через ADB поместите папку parity-v30 в {ANDROID}."))
    summary = (f"{dev['model']} · Android {dev['android_release']}" if meta["selected_device"]
               else next(c.detail for c in checks if c.key == "device"))
    return report("android", checks, meta, summary)


def analyze_system(serial=None):
    os_info = read_os_release()
    return dict(os=os_info.get("PRETTY_NAME", platform.system()), arch=platform.machine(),
                session=os.getenv("XDG_SESSION_TYPE", "unknown"),
                linux=check_linux_compatibility(os_info),
                android=check_android_compatibility(os_info, serial))


def recheck_android(previous):
    serial = previous.get("selected_device")
    if not serial or not previous.get("bundle"):
        raise ValueError("Сначала выберите устройство и проверьте комплект.")
    current = check_android_compatibility(read_os_release(), serial)
    meta = current["meta"]
    if not current["ready"]:
        raise ValueError(next(c["detail"] for c in current["checks"] if c["status"] == "fail"))
    if (meta["selected_device"] != serial or meta["bundle"] != previous["bundle"]
            or meta["device"].get("transport_id") != previous["device"].get("transport_id")
            or meta["identical"] != previous["identical"]):
        raise ValueError("Устройство или комплект изменились. Повторите проверку.")
    return meta
