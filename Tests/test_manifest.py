# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause

"""Run from the repository root: python3 -m unittest discover -s Tests"""
import pathlib
import shlex
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "Build"))
sys.dont_write_bytecode = True
import manifest  # noqa: E402

DEVICE = ROOT / "Devices/Xiaomi/Rosemary"


class ManifestTest(unittest.TestCase):
    def load_changed(self, old="", new="", firmware="a.bin\n"):
        text = (DEVICE / "Device.toml").read_text()
        self.assertIn(old, text)
        with tempfile.TemporaryDirectory() as directory:
            path = pathlib.Path(directory, "Device.toml")
            path.write_text(text.replace(old, new, 1))
            pathlib.Path(directory, "Firmware.list").write_text(firmware)
            return manifest.load(path)

    def test_rosemary_profile_names_files_that_exist(self):
        profile = manifest.load(DEVICE / "Device.toml")
        self.assertTrue((ROOT / profile["KERNEL_SOURCE"] / "Source.lock").is_file())
        self.assertTrue((DEVICE / profile["KERNEL_FRAGMENT"]).is_file())
        # Packaging is grouped by owner, so a package is found by its declared source name.
        sources = {
            line.split(":", 1)[1].strip()
            for control in ROOT.glob("Packaging/**/debian/control")
            for line in control.read_text().splitlines()
            if line.startswith("Source:")
        }
        for package in profile["SYSTEM_PACKAGES"].split():
            self.assertIn(package, sources)
        self.assertEqual(profile["BOOT_WRITABLE"], "boot_a userdata")

    def test_invalid_profiles_are_rejected(self):
        for old, new in [
            ('slot = "a"\n', ""),
            ('slot = "a"', 'slot = "a"\nextra = "x"'),
            ('slot = "a"', "slot = 1"),
            ('partition = "boot_a"', 'partition = "lk_a"'),
            ('fragment = "Kernel.config"', 'fragment = "../Kernel.config"'),
            ('source = "Kernel/Mt6785"', 'source = "/tmp"'),
            ('packages = ["veyrune-device-rosemary"]', 'packages = ["a b"]'),
        ]:
            with self.subTest(new=new), self.assertRaises(ValueError):
                self.load_changed(old, new)

    def test_invalid_firmware_lists_are_rejected(self):
        for firmware in ["# nothing\n", "a.bin\na.bin\n", "../a.bin\n", "/a.bin\n"]:
            with self.subTest(firmware=firmware), self.assertRaises(ValueError):
                self.load_changed(firmware=firmware)

    def test_output_is_safe_to_evaluate_in_a_shell(self):
        name = """Note '10S' $(exit 9); "x" `y`"""
        with tempfile.TemporaryDirectory() as directory:
            text = (DEVICE / "Device.toml").read_text()
            text = text.replace('name = "Redmi Note 10S"', f"name = '''{name}'''")
            pathlib.Path(directory, "Device.toml").write_text(text)
            pathlib.Path(directory, "Firmware.list").write_text("a.bin\n")
            printed = subprocess.run(
                [sys.executable, "-B", str(ROOT / "Build/manifest.py"), f"{directory}/Device.toml"],
                check=True, capture_output=True, text=True).stdout
        script = f"set -e\neval {shlex.quote(printed)}\nprintf %s \"$DEVICE_NAME\""
        result = subprocess.run(["sh", "-c", script], check=True, capture_output=True, text=True)
        self.assertEqual(result.stdout, name)


if __name__ == "__main__":
    unittest.main()
