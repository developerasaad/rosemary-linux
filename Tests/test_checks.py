# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause

"""Run from the repository root: python3 -m unittest discover -s Tests"""
import io
import pathlib
import subprocess
import sys
import tarfile
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "Build"))
sys.dont_write_bytecode = True
import checks  # noqa: E402

FIRMWARE = {"mediatek/mt6785/scp-ext.img", "rosemary/nvdata/APCFG/APRDEB/WIFI"}
# Assembled here so that this file does not trip the check itself.
PRIVATE_KEY = b"-----BEGIN OPENSSH " + b"PRIVATE KEY-----\n"


class FormatTest(unittest.TestCase):
    def test_clean_text_passes(self):
        self.assertEqual(checks.check_format("a.sh", b"set -e\n\tindented\n"), [])
        self.assertEqual(checks.check_format("empty", b""), [])

    def test_hygiene_errors_are_reported(self):
        for data in [b"a \n", b"a\t\n", b"a\r\n", b"a", b"\xff\n"]:
            with self.subTest(data=data):
                self.assertTrue(checks.check_format("a.sh", data))

    def test_patches_are_left_alone(self):
        self.assertEqual(checks.check_format("Kernel/x.patch", b" \n"), [])


class BoundaryTest(unittest.TestCase):
    def test_device_names_and_paths_in_shared_source_fail(self):
        for text in [b'#include "../../Devices/Xiaomi/Rosemary/Pins.h"\n', b"/sys/mt6785\n",
                     b"Mali-G76\n", b"MaliG76\n", b"use mali\n", b"MediaTek\n", b"rosemary\n"]:
            with self.subTest(text=text):
                self.assertTrue(checks.check_boundary("System/Shell/Home.cpp", text))
        self.assertTrue(checks.check_boundary("Base/Packages/rosemary.list", b""))
        self.assertTrue(checks.check_boundary("Packaging/veyrune-shell/debian/rules", b"xiaomi\n"))

    def test_ordinary_words_pass(self):
        text = b"normalize abnormality malicious format1234 devices\n"
        self.assertEqual(checks.check_boundary("System/Shell/Home.cpp", text), [])

    def test_device_owned_files_may_name_the_device(self):
        for path in ["Devices/Xiaomi/Rosemary/Device.toml", "Build/common.sh",
                     "Packaging/veyrune-device-rosemary/debian/control"]:
            self.assertEqual(checks.check_boundary(path, b"xiaomi rosemary\n"), [])


class PrivateTest(unittest.TestCase):
    def test_private_files_and_secrets_fail(self):
        for path, data in [
            ("private/account", b""), ("out/boot.bin", b""), ("Tests/dev_ed25519", b""),
            ("Devices/a/scp-ext.img", b""), ("Devices/a/WIFI", b""), ("a.img", b""),
            ("notes.txt", PRIVATE_KEY),
            ("notes.txt", b"ghp_" + b"a" * 36),
            ("notes.txt", b"user:$6$" + b"saltsalt$" + b"a" * 86),
        ]:
            with self.subTest(path=path, data=data[:8]):
                self.assertTrue(checks.check_private(path, data, FIRMWARE))

    def test_public_files_pass(self):
        for path in ["Devices/Xiaomi/Rosemary/Firmware.list", "Tests/test_checks.py",
                     "device/desktop/etc/apt/keyrings/cutefish.asc"]:
            data = (ROOT / path).read_bytes() if (ROOT / path).is_file() else b""
            self.assertEqual(checks.check_private(path, data, FIRMWARE), [], path)

    def test_artifacts_with_private_members_fail(self):
        def build(directory, members):
            path = pathlib.Path(directory, "root.tar")
            with tarfile.open(path, "w") as tar:
                for name in members:
                    tar.addfile(tarfile.TarInfo(name), io.BytesIO())
            return checks.check_artifacts([directory], FIRMWARE)

        with tempfile.TemporaryDirectory() as directory:
            self.assertEqual(build(directory, ["./etc/ssh/sshd_config", "./usr/lib/firmware/regulatory.db",
                                               "./usr/share/doc/x/authorized_keys"]), [])
        for member in ["./etc/ssh/ssh_host_ed25519_key", "./root/.ssh/authorized_keys",
                       "./usr/lib/firmware/mediatek/mt6785/scp-ext.img"]:
            with self.subTest(member=member), tempfile.TemporaryDirectory() as directory:
                self.assertEqual(len(build(directory, [member])), 1)

    def test_an_empty_artifact_directory_fails(self):
        with tempfile.TemporaryDirectory() as directory:
            self.assertTrue(checks.check_artifacts([directory], FIRMWARE))


class ActionsTest(unittest.TestCase):
    def test_only_commit_pins_pass(self):
        pinned = b"      - uses: actions/checkout@" + b"0" * 40 + b" # v7\n"
        self.assertEqual(checks.check_actions(".github/workflows/a.yml", pinned), [])
        for use in [b"      - uses: actions/checkout@v7\n", b"        uses: a/b@main\n",
                    b"    uses: a/b@0123abc\n"]:
            with self.subTest(use=use):
                self.assertTrue(checks.check_actions(".github/workflows/a.yml", use))


class TreeTest(unittest.TestCase):
    def test_only_tracked_files_are_checked(self):
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            subprocess.run(["git", "init", "-q", directory], check=True)
            (root / "tracked").write_text("trailing \n")
            (root / "untracked").write_text("trailing \n")
            subprocess.run(["git", "-C", directory, "add", "tracked"], check=True)
            self.assertEqual(checks.check_tree(root), ["tracked: line 1: trailing whitespace"])


if __name__ == "__main__":
    unittest.main()
