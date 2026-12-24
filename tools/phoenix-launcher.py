#!/usr/bin/env python3
"""First Phoenix desktop launcher for Linux and Android."""

from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import threading
from datetime import datetime
from pathlib import Path

from phoenix_checks import (ROOT, LAUNCHER, NATIVE, analyze_system, check_linux_compatibility,
                            check_android_compatibility, read_os_release, recheck_android)

ASSETS = LAUNCHER / "tools/launcher-ui"


def run_gui(serial=None):
    import gi
    gi.require_version("Gtk", "4.0")
    gi.require_version("Adw", "1")
    from gi.repository import Adw, Gdk, GLib, Gtk, Pango

    def box(vertical=False, space=0, css="", **kwargs):
        widget = Gtk.Box(orientation=Gtk.Orientation.VERTICAL if vertical else Gtk.Orientation.HORIZONTAL,
                         spacing=space, **kwargs)
        for name in css.split():
            widget.add_css_class(name)
        return widget

    def label(text="", css="", **kwargs):
        widget = Gtk.Label(label=text, xalign=0, **kwargs)
        for name in css.split():
            widget.add_css_class(name)
        return widget

    def short(widget, text):
        widget.set_text(text)
        widget.set_tooltip_text(text)
        widget.set_ellipsize(Pango.EllipsizeMode.END)
        widget.set_max_width_chars(1)

    def icon(name, size=16):
        return Gtk.Image(icon_name=name + "-symbolic", pixel_size=size)

    def button(title, fn, css="", symbol=None):
        widget = Gtk.Button()
        for name in css.split():
            widget.add_css_class(name)
        if symbol:
            row = box(space=8, halign=Gtk.Align.CENTER)
            row.append(icon(symbol))
            row.append(label(title))
            widget.set_child(row)
        else:
            widget.set_label(title)
        widget.connect("clicked", lambda *_: fn())
        return widget

    def scroll(inner):
        wrapper = Gtk.ScrolledWindow(vexpand=True, hexpand=True)
        wrapper.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        wrapper.set_child(Adw.Clamp(child=inner, maximum_size=1160, tightening_threshold=1060))
        return wrapper

    def page():
        return box(True, 20, margin_start=26, margin_end=26, margin_top=23, margin_bottom=22)

    def clear(widget):
        while child := widget.get_first_child():
            widget.remove(child)

    class Window(Adw.ApplicationWindow):
        def __init__(self, app):
            super().__init__(application=app, title="First Phoenix")
            self.set_default_size(986, 730)
            self.serial = serial
            self.reports = {}
            self.pending = set()
            self.task = False
            self.cards = {}
            self.details = {}
            self.tabs = {}
            self.breakpoint = Adw.Breakpoint.new(Adw.BreakpointCondition.parse("max-width: 854px"))
            self.set_size_request(520, 420)
            self.add_breakpoint(self.breakpoint)
            self.breakpoint.connect("apply", lambda *_: self.layout(True))
            self.breakpoint.connect("unapply", lambda *_: self.layout(False))
            self.narrow = False
            self.groups = {}
            self.stack = Gtk.Stack(vexpand=True, transition_type=Gtk.StackTransitionType.CROSSFADE,
                                   transition_duration=150)
            root = box(True)
            self.set_content(root)
            header = Adw.HeaderBar()
            logo = box(space=9)
            logo.append(Gtk.Image(file=str(ASSETS / "mark.svg"), pixel_size=32))
            logo.append(label("First Phoenix", "brand"))
            header.pack_start(logo)
            tabs = box(css="tabs", valign=Gtk.Align.CENTER)
            for key, title in [("overview", "Обзор"), ("linux", "Linux"), ("android", "Android")]:
                tab = Gtk.ToggleButton(label=title)
                if self.tabs:
                    tab.set_group(self.tabs["overview"])
                tab.connect("toggled", lambda t, k=key: t.get_active() and self.stack.set_visible_child_name(k))
                tabs.append(tab)
                self.tabs[key] = tab
            header.set_title_widget(tabs)
            self.refresh = Gtk.Button(icon_name="view-refresh-symbolic", tooltip_text="Проверить заново (Ctrl+R)")
            self.refresh.connect("clicked", lambda *_: self.scan())
            header.pack_end(self.refresh)
            root.append(header)
            root.append(self.stack)

            overview = page()
            hero = box(True, 5, "hero", vexpand=False)
            tall = Adw.Breakpoint.new(Adw.BreakpointCondition.parse("min-height: 870px and min-width: 855px"))
            self.add_breakpoint(tall)
            tall.add_setter(hero, "height-request", 220)
            tall.add_setter(overview, "spacing", 28)
            hero.append(label("BY WESS_ON", "author", vexpand=True, valign=Gtk.Align.END))
            hero.append(label("Discord Phoenix", "hero-title"))
            self.caption = label("Проверяем совместимость…", "subtitle", vexpand=True, valign=Gtk.Align.START)
            hero.append(self.caption)
            overview.append(hero)
            self.tiles = box(space=20, homogeneous=True, vexpand=True)
            self.breakpoint.add_setter(self.tiles, "orientation", Gtk.Orientation.VERTICAL)
            self.breakpoint.add_setter(logo, "visible", False)
            overview.append(self.tiles)
            self.stack.add_named(scroll(overview), "overview")
            for key in ("linux", "android"):
                tile = box(True, 15, f"card {key}")
                self.cards[key] = tile
                self.tiles.append(tile)
                self.details[key] = page()
                self.stack.add_named(scroll(self.details[key]), key)
            self.tabs["overview"].set_active(True)
            self.journal = Gtk.CheckButton(label="Журнал удалённых сообщений", active=True)
            self.debug = Gtk.CheckButton(label="Диагностика")
            self.no_plugins = Gtk.CheckButton(label="Без Lua-плагинов")
            footer = box(space=10, css="footer")
            self.spinner = Gtk.Spinner()
            self.status = label("", "muted", hexpand=True)
            self.toggle = Gtk.ToggleButton(label="Журнал")
            self.toggle.add_css_class("flat")
            self.toggle.connect("toggled", lambda t: self.log_scroll.set_visible(t.get_active()))
            footer.append(self.spinner)
            footer.append(self.status)
            footer.append(self.toggle)
            root.append(footer)
            self.log = Gtk.TextView(editable=False, wrap_mode=Gtk.WrapMode.WORD_CHAR,
                                    left_margin=20, right_margin=20, top_margin=12, bottom_margin=12)
            self.log.add_css_class("log")
            self.log_scroll = Gtk.ScrolledWindow(visible=False, min_content_height=126, child=self.log)
            root.append(self.log_scroll)
            keys = Gtk.EventControllerKey()
            keys.connect("key-pressed", self.key_pressed)
            self.add_controller(keys)
            self.scan()

        def layout(self, narrow):
            self.narrow = narrow
            for group in self.groups.values():
                group.set_orientation(Gtk.Orientation.VERTICAL if narrow else Gtk.Orientation.HORIZONTAL)

        def key_pressed(self, _, key, code, mods):
            if key == Gdk.KEY_F5 or (mods & Gdk.ModifierType.CONTROL_MASK and key in (Gdk.KEY_r, Gdk.KEY_R)):
                self.scan()
                return True
            return False

        def append_log(self, line):
            buf = self.log.get_buffer()
            buf.insert(buf.get_end_iter(), line.rstrip() + "\n")
            self.log.scroll_to_iter(buf.get_end_iter(), 0, False, 0, 0)

        def scan(self, keys=("linux", "android")):
            if self.pending or self.task:
                return
            self.pending.update(keys)
            self.refresh.set_sensitive(False)
            self.spinner.start()
            short(self.status, "Проверяем совместимость…")
            for key in keys:
                self.reports.pop(key, None)
                self.render(key)
                threading.Thread(target=self.worker, args=(key, self.serial), daemon=True).start()

        def worker(self, key, selected):
            try:
                info = read_os_release()
                data = (check_linux_compatibility(info) if key == "linux"
                        else check_android_compatibility(info, selected))
            except Exception as exc:
                data = dict(verdict="Ошибка проверки", ready=False, passed=0, meta={}, summary=str(exc),
                            checks=[dict(status="fail", title="Проверка", detail=str(exc), hint="Повторите проверку.")])
            GLib.idle_add(self.apply_report, key, data)

        def apply_report(self, key, data):
            self.pending.discard(key)
            self.reports[key] = data
            if key == "android" and data["meta"].get("selected_device"):
                self.serial = data["meta"]["selected_device"]
            self.render(key)
            self.append_log(f"{key.title()} · {data['verdict']} · {data['summary']}")
            for item in data["checks"]:
                if item["status"] != "ok":
                    self.append_log(item["title"] + " · " + item["detail"])
            if not self.pending and not self.task:
                self.spinner.stop()
                self.refresh.set_sensitive(True)
                short(self.status, "Последняя проверка  ·  " + datetime.now().strftime("%H:%M:%S"))
            elif self.pending and not self.task:
                short(self.status, "Проверяем Android и подписи APK…" if "android" in self.pending else "Проверяем Linux…")

        def render(self, key):
            linux = key == "linux"
            title = "Linux" if linux else "Android"
            data = self.reports.get(key, {})
            ready = data.get("ready", False)
            meta = data.get("meta", {})
            bundle = meta.get("bundle") or {}
            dev = meta.get("device", {})
            checks = data.get("checks", [])
            issues = [c for c in checks if c["status"] != "ok"]
            failure = next((c for c in issues if c["status"] == "fail"), None)
            state = "" if not data else "fail" if failure else "warn" if issues else "ok"
            tile, detail = self.cards[key], self.details[key]
            clear(tile)
            clear(detail)
            for parent in (tile, detail):
                top = box(space=12, css=key)
                glyph = icon("computer" if linux else "phone", 25)
                glyph.add_css_class("glyph")
                top.append(glyph)
                top.append(label(title, "platform", hexpand=True))
                status = box(space=6, css="status " + state, valign=Gtk.Align.CENTER)
                if state:
                    status.append(icon({"ok": "object-select", "warn": "dialog-warning",
                                        "fail": "dialog-error"}[state], 14))
                status.append(label(data.get("verdict", "Проверка…")))
                top.append(status)
                parent.append(top)
            rows = ([("Система", meta.get("os_pretty")), ("Архитектура", meta.get("arch")), ("Сеанс", meta.get("session")),
                     ("Версия Phoenix", meta.get("phoenix_version"))] if linux else
                    [("Устройство", "Xiaomi Pad 5" if dev.get("device") == "nabu" else dev.get("model")), ("Система", "Android " + dev["android_release"] if dev else ""),
                     ("Архитектура", dev.get("abi")), ("Сборка", bundle.get("name"))])
            for name, value in rows:
                line = box(space=12, vexpand=True)
                line.append(label(name, "muted"))
                right = label("", "value", hexpand=True)
                right.set_xalign(1)
                short(right, value or "—")
                line.append(right)
                tile.append(line)
            tile.append(Gtk.Separator(css_classes=["separator"]))
            link = button("", lambda: self.tabs[key].set_active(True), "flat details")
            link_box = box(space=8)
            link_box.append(icon("view-list-bullet", 17))
            info = label("", hexpand=True)
            short(info, failure["title"] if failure else "Совместимость")
            link_box.append(info)
            link_box.append(label(f"{data['passed']} из {len(checks)}" if data else "…", state))
            link_box.append(icon("go-next", 14))
            link.set_child(link_box)
            tile.append(link)

            if not linux and meta.get("devices"):
                devices = meta["devices"]
                options = ["Выберите устройство"] + [f"{d['model']}  ·  {d['serial']}  ·  {d['state']}" for d in devices]
                picker = Gtk.DropDown.new_from_strings(options)
                picker.set_selected(next((i for i, d in enumerate(devices, 1) if d["serial"] == self.serial), 0))
                picker.connect("notify::selected", self.choose, devices)
                detail.append(picker)
            if linux:
                opts = box(self.narrow, space=12)
                self.groups["options"] = opts
                for opt in (self.journal, self.debug, self.no_plugins):
                    if parent := opt.get_parent():
                        parent.remove(opt)
                    opts.append(opt)
                detail.append(opts)
            run = linux or meta.get("identical")
            action = self.launch_linux if linux else self.start_android if run else self.confirm_install
            action_text = "Запустить Discord" if run else "Установить по ADB"
            for parent in (tile, detail):
                btn = button(action_text, action, "primary", "media-playback-start" if run else "folder-download")
                btn.set_sensitive(ready)
                btn.set_tooltip_text(failure["detail"] if failure else None)
                if parent is tile:
                    parent.append(btn)
                else:
                    actions = box(self.narrow, space=10)
                    self.groups[key] = actions
                    btn.set_hexpand(True)
                    actions.append(btn)
                    if linux:
                        build = button("Собрать модуль", self.build_linux)
                        build.set_sensitive(meta.get("can_build", False))
                        if not (ROOT / "RELEASE.sha256").exists():
                            actions.append(build)
                        actions.append(button("Создать ярлык", self.shortcut))
                    else:
                        actions.append(button("Проверить APK", lambda: self.scan(("android",))))
                        folder = button("Папка APK", self.open_folder)
                        folder.set_sensitive(bool(bundle.get("replace_dir")))
                        actions.append(folder)
                    detail.append(actions)
            detail.append(label("Результаты проверки" if data else "Проверяем совместимость…", "section"))
            if checks:
                sheet = box(True, css="sheet")
                detail.append(sheet)
                for i, check in enumerate(sorted(checks, key=lambda c: ["fail", "warn", "ok"].index(c["status"]))):
                    if i:
                        sheet.append(Gtk.Separator(css_classes=["separator"]))
                    row = box(space=14, margin_top=12, margin_bottom=12)
                    st = check["status"]
                    glyph = icon({"ok": "object-select", "warn": "dialog-warning", "fail": "dialog-error"}[st], 19)
                    glyph.add_css_class(st)
                    row.append(glyph)
                    text = box(True, 3, hexpand=True)
                    text.append(label(check["title"], "value"))
                    for value, cls in [(check["detail"], "muted"), (check["hint"], st)]:
                        if value:
                            text.append(label(value, cls, wrap=True, wrap_mode=Pango.WrapMode.WORD_CHAR, selectable=True))
                    row.append(text)
                    sheet.append(row)
            count = sum(d["ready"] for d in self.reports.values())
            self.caption.set_text("Проверяем совместимость…" if self.pending else
                                  ["Проверьте требования к устройствам", "Доступно одно устройство",
                                   "Оба устройства прошли проверку"][count])

        def choose(self, picker, _, devices):
            if not 1 <= picker.get_selected() <= len(devices):
                if self.serial:
                    picker.set_selected(next((i for i, d in enumerate(devices, 1)
                                              if d["serial"] == self.serial), 0))
                return
            if not self.pending and not self.task:
                self.serial = devices[picker.get_selected() - 1]["serial"]
                self.scan(("android",))

        def background(self, title, action, refresh=(), after_success=False):
            if self.task:
                return
            self.task = True
            self.stack.set_sensitive(False)
            self.refresh.set_sensitive(False)
            self.spinner.start()
            short(self.status, title)
            self.append_log(title)

            def done(message, success):
                self.task = False
                self.stack.set_sensitive(True)
                self.refresh.set_sensitive(not self.pending)
                if not self.pending:
                    self.spinner.stop()
                self.append_log(message)
                short(self.status, message)
                if not success:
                    self.toggle.set_active(True)
                if refresh and (not success or after_success):
                    self.scan(refresh)

            def work():
                try:
                    GLib.idle_add(done, action(), True)
                except Exception as exc:
                    GLib.idle_add(done, f"Ошибка · {exc}", False)
            threading.Thread(target=work, daemon=True).start()

        def stream(self, args):
            with subprocess.Popen(args, cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                  text=True, errors="replace", bufsize=1) as proc:
                for line in proc.stdout:
                    GLib.idle_add(self.append_log, line)
                if proc.wait():
                    raise ValueError(f"{args[0]} завершился с кодом {proc.returncode}")

        def build_linux(self):
            def task():
                build = str(NATIVE / "build")
                self.stream(["cmake", "-S", str(NATIVE), "-B", build, "-G", "Ninja",
                             "-DCMAKE_BUILD_TYPE=Release", "-DWESS_PLUGIN_TESTS=ON"])
                self.stream(["cmake", "--build", build])
                self.stream(["ctest", "--test-dir", build, "--output-on-failure", "--no-tests=error"])
                return "Сборка и тесты завершены"
            self.toggle.set_active(True)
            self.background("Собираем модуль…", task, ("linux",), after_success=True)

        def shortcut(self):
            def task():
                self.stream(["/usr/bin/bash", str(ROOT / "tools/phoenix-native-desktop.sh")])
                return "Ярлык создан"
            self.background("Создаём ярлык…", task)

        def launch_linux(self):
            env = os.environ.copy()
            env["WESS_DELETE_OBSERVE"] = "1" if self.journal.get_active() else "0"
            if self.debug.get_active():
                env.update(WESS_DELETE_DEBUG="1", WESS_ROW_CHECK="1", WESS_NATIVE_DEBUG="1")
            if self.no_plugins.get_active():
                env["WESS_PLUGINS_OFF"] = "1"

            def task():
                data = check_linux_compatibility(read_os_release())
                if not data["ready"]:
                    raise ValueError(next(c["detail"] for c in data["checks"] if c["status"] == "fail"))
                env["DISCORD_PHOENIX_BIN"] = data["meta"]["phoenix_path"]
                path = Path(GLib.get_user_runtime_dir()) / "wess-phoenix-live.log"
                with path.open("ab") as log:
                    proc = subprocess.Popen(["/usr/bin/bash", str(ROOT / "tools/phoenix-native.sh")],
                                            cwd=ROOT, env=env, stdin=subprocess.DEVNULL,
                                            stdout=log, stderr=log, start_new_session=True)
                try:
                    rc = proc.wait(timeout=1.5)
                except subprocess.TimeoutExpired:
                    return f"Запуск Phoenix · журнал {path}"
                if rc:
                    raise ValueError(f"Код запуска {rc} · журнал {path}")
                return "Команда запуска завершена"
            self.background("Проверяем Linux перед запуском…", task, ("linux",))

        def open_folder(self):
            path = self.reports["android"]["meta"]["bundle"]["replace_dir"]
            if shutil.which("xdg-open"):
                subprocess.Popen(["xdg-open", path], start_new_session=True)
            else:
                short(self.status, path)

        def start_android(self):
            previous = self.reports["android"]["meta"]

            def task():
                meta = recheck_android(previous)
                if not meta["identical"]:
                    raise ValueError("Сборка не установлена")
                self.stream(["adb", "-s", meta["selected_device"], "shell", "am", "start",
                             "-a", "android.intent.action.MAIN", "-c", "android.intent.category.LAUNCHER",
                             "-p", "com.discord"])
                return "Команда запуска отправлена на Android"
            self.background("Проверяем устройство перед запуском…", task, ("android",))

        def confirm_install(self):
            previous = self.reports["android"]["meta"]
            bundle = previous["bundle"]
            if not bundle.get("apks"):
                return
            dlg = Adw.MessageDialog.new(self, "Установить Discord Phoenix?",
                f"{previous['device']['model']} · {previous['selected_device']}\n"
                f"{bundle['name']} · 6 APK · {bundle['total_mb']} МБ\n\n"
                "ADB установит или обновит com.discord. Лаунчер не удаляет приложения.")
            dlg.add_response("cancel", "Отмена")
            dlg.add_response("install", "Установить")
            dlg.set_default_response("cancel")
            dlg.set_close_response("cancel")
            dlg.set_response_appearance("install", Adw.ResponseAppearance.SUGGESTED)

            def task():
                meta = recheck_android(previous)
                if meta["identical"]:
                    raise ValueError("Эта сборка уже установлена")
                self.stream(["adb", "-s", meta["selected_device"], "install-multiple", "-r", *bundle["apks"]])
                return "Установка завершена"

            def respond(_, response):
                if response == "install":
                    self.background("Проверяем устройство и устанавливаем APK…", task, ("android",), after_success=True)
            dlg.connect("response", respond)
            dlg.present()

    if not hasattr(Adw, "Breakpoint"):
        raise SystemExit("Для окна нужен libadwaita 1.4 или новее. Диагностика доступна с --check-json.")
    app = Adw.Application(application_id="dev.wess.phoenix.launcher")

    def activate(application):
        win = application.get_active_window()
        if not win:
            Adw.StyleManager.get_default().set_color_scheme(Adw.ColorScheme.FORCE_DARK)
            provider = Gtk.CssProvider()
            provider.load_from_path(str(ASSETS / "style.css"))
            Gtk.StyleContext.add_provider_for_display(Gdk.Display.get_default(), provider,
                                                       Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION)
            win = Window(application)
        win.present()

    app.connect("activate", activate)
    return app.run([])


def main():
    parser = argparse.ArgumentParser(description="First Phoenix · Linux и Android")
    parser.add_argument("--check-json", action="store_true", help="Вывести диагностику в JSON без окна")
    parser.add_argument("--device", help="Серийный номер из adb devices")
    args = parser.parse_args()
    if args.check_json:
        print(json.dumps(analyze_system(args.device), ensure_ascii=False, indent=2))
        return 0
    try:
        return run_gui(args.device)
    except (ImportError, ValueError) as exc:
        raise SystemExit(f"Для окна установите PyGObject, GTK 4 и libadwaita 1.4+. {exc}") from exc


if __name__ == "__main__":
    raise SystemExit(main())
