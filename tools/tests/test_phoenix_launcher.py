"""Offline checks for the First Phoenix launch and installation gates."""

from pathlib import Path
import hashlib
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import phoenix_checks as c


class ManifestTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        self.directory = root / "parity-v30"
        self.folder = self.directory / "dist/android/replace"
        self.folder.mkdir(parents=True)
        self.manifest = self.directory / "apk-manifest.sha256"
        self.lines = []
        for name in sorted(c.APK_NAMES):
            path = self.folder / name
            path.write_bytes(name.encode())
            self.lines.append(hashlib.sha256(name.encode()).hexdigest() + "  dist/android/replace/" + name)
        self.manifest.write_text("\n".join(self.lines))
        with patch.object(c, "ANDROID", root):
            self.bundle = c.find_latest_android_bundle()

    def test_exact(self):
        self.assertEqual(set(c.verify_apk_manifest(self.bundle)), c.APK_NAMES)

    def test_incomplete_duplicate_and_traversal(self):
        for lines in (self.lines[:-1], self.lines + self.lines[:1],
                      [self.lines[0].replace("base.apk", "../base.apk")] + self.lines[1:]):
            self.manifest.write_text("\n".join(lines))
            with self.assertRaises(ValueError):
                c.verify_apk_manifest(self.bundle)

    def test_modified(self):
        (self.folder / "base.apk").write_text("different")
        with self.assertRaises(ValueError):
            c.verify_apk_manifest(self.bundle)

    def test_extra(self):
        (self.folder / "extra.apk").touch()
        with self.assertRaises(ValueError):
            c.verify_apk_manifest(self.bundle)


class DeviceTests(unittest.TestCase):
    def setUp(self):
        self.devices = [dict(serial="usb1", state="device", model="pad", transport_id="1")]
        self.info = dict(model="pad", android_release="13", sdk=33, abilist="arm64-v8a", abi="arm64-v8a")
        self.bundle = dict(name="parity-v30", min_api=33, total_bytes=1048576, total_mb=1, version_code=359024)
        self.patches = {}
        for name, result in dict(adb_devices=self.devices, device_info=self.info,
                                 find_latest_android_bundle=self.bundle, verify_apk_manifest={"hash": "ok"},
                                 inspect_bundle=None, check_installed=(False, "fresh"), shell="fs 1 1 10000").items():
            mock = patch.object(c, name, return_value=result)
            self.patches[name] = mock.start()
            self.addCleanup(mock.stop)

    def read(self, serial=None):
        return c.check_android_compatibility({}, serial)

    def test_failed_checks_never_recommend(self):
        for key, value in (("sdk", 32), ("abilist", "not-arm64-v8a"), ("abilist", "x86_64")):
            with patch.dict(self.info, {key: value}):
                data = self.read()
                self.assertFalse(data["ready"])
                self.assertFalse(data["recommended"])

    def test_disconnected(self):
        old = self.read()["meta"]
        self.devices.clear()
        with self.assertRaises(ValueError):
            c.recheck_android(old)

    def test_no_first_device_fallback(self):
        self.devices.append(dict(self.devices[0], serial="usb2"))
        self.assertFalse(self.read()["ready"])
        self.assertEqual("usb2", self.read("usb2")["meta"]["selected_device"])
        self.assertFalse(self.read("usb3")["ready"])

    def test_reconnected(self):
        old = self.read()["meta"]
        self.devices[0] = dict(self.devices[0], transport_id="2")
        with self.assertRaises(ValueError):
            c.recheck_android(old)

    def test_authorization(self):
        for state in ("offline", "unauthorized"):
            self.devices[0]["state"] = state
            self.assertFalse(self.read()["ready"])
        self.patches["device_info"].assert_not_called()

    def test_space(self):
        for output in ("fs 1 1 500", "", "fs 1 1 ?"):
            self.patches["shell"].return_value = output
            self.assertIn("space", self.read()["blockers"])

    def test_already_installed(self):
        self.patches["check_installed"].return_value = True, "identical"
        data = self.read()
        self.assertTrue(data["ready"])
        self.assertTrue(c.recheck_android(data["meta"])["identical"])

    def test_certificate_or_version(self):
        self.patches["check_installed"].side_effect = ValueError("different signer")
        self.assertIn("installed", self.read()["blockers"])

    def test_reference_only_never_enables_install(self):
        self.patches["find_latest_android_bundle"].return_value = None
        self.assertIn("bundle", self.read()["blockers"])
        self.patches["check_installed"].return_value = True, "identical"
        data = self.read()
        self.assertTrue(data["ready"])
        self.assertTrue(data["meta"]["identical"])

    def test_mismatch_blocks(self):
        self.patches["verify_apk_manifest"].side_effect = ValueError("bad hash")
        self.assertIn("manifest", self.read()["blockers"])
        self.patches["inspect_bundle"].assert_not_called()


class LinuxTests(unittest.TestCase):
    def test_invalid_override_does_not_fallback(self):
        with patch.dict(c.os.environ, {"DISCORD_PHOENIX_BIN": "/nonexistent/client"}):
            _, path = c.find_phoenix()
            self.assertFalse(c.elf_check(path, client=True)[0])

    def test_env_only_wayland_does_not_pass(self):
        with patch.dict(c.os.environ, {"WAYLAND_DISPLAY": "/nonexistent/socket", "XDG_SESSION_TYPE": "wayland"}):
            self.assertFalse(c.wayland_check()[0])

    def test_bogus_elf(self):
        with tempfile.NamedTemporaryFile() as f:
            f.write(b"not an ELF")
            f.flush()
            self.assertFalse(c.elf_check(Path(f.name))[0])

    def test_warning_not_blocking(self):
        data = c.report("linux", [c.CheckItem("helpers", "", "warn", "")], {}, "")
        self.assertTrue(data["ready"])
        self.assertFalse(data["recommended"])


if __name__ == "__main__":
    unittest.main()
