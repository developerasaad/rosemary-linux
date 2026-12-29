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


# Assembled here, so that no test input reads as this file's own notice.
OWNER_LINE = "Copyright (c) 2026 " + "Asaad Khan"
BSD_LINE = "SPDX-License-Identifier: " + "BSD-3-Clause"
class NoticeTest(unittest.TestCase):
    def check(self, path, text, sidecar=None):
        return checks.check_notices(path, text.encode(), sidecar or {})
    def test_a_header_in_any_comment_style_passes(self):
        for path, text in [
            ("Build/a.sh", f"#!/bin/sh\n# {OWNER_LINE}\n# {BSD_LINE}\nset -e\n"),
            ("System/a.cpp", f"// {OWNER_LINE}\n// {BSD_LINE}\n"),
            ("System/a.h", f"/* {BSD_LINE}\n * {OWNER_LINE}\n */\n"),
            ("README.md", f"<!--\n{OWNER_LINE}\n{BSD_LINE}\n-->\n# title\n"),
            ("System/a.svg", f'<?xml version="1.0"?>\n<!-- {BSD_LINE}\n{OWNER_LINE} -->\n<svg/>\n'),
        ]:
            with self.subTest(path=path):
                self.assertEqual(self.check(path, text), [])
    def test_missing_or_misplaced_notices_fail(self):
        for text, problems in [
            ("", 2), ("set -e\n", 2), (f"# {OWNER_LINE}\n", 1), (f"# {BSD_LINE}\n", 1),
            (f"set -e\n# {OWNER_LINE}\n# {BSD_LINE}\n", 2),  # below the header
            (f'x="{OWNER_LINE} {BSD_LINE}"\n', 2),  # not a comment
            (f"# {OWNER_LINE}\n# SPDX-License-Identifier: MIT\n", 1),  # not this file's licence
        ]:
            with self.subTest(text=text):
                self.assertEqual(len(self.check("Build/a.sh", text)), problems)
    def test_a_sidecar_entry_stands_for_a_header(self):
        sidecar = {"a/hostname": (OWNER_LINE, "BSD-3-Clause")}
        self.assertEqual(self.check("a/hostname", "rosemary\n", sidecar), [])
        self.assertTrue(self.check("b/hostname", "rosemary\n", sidecar))
    def test_patches_need_the_notice_before_the_diff(self):
        notice = f"{OWNER_LINE}\n{BSD_LINE}\n\n"
        diff = "diff --git a/x b/x\n--- a/x\n+++ b/x\n@@ -1 +1,2 @@\n a\n+b\n"
        added = f"diff --git a/x b/x\n@@ -0,0 +1,2 @@\n+// {OWNER_LINE}\n+// {BSD_LINE}\n"
        self.assertEqual(self.check("Kernel/new.patch", notice + diff), [])
        self.assertEqual(len(self.check("Kernel/new.patch", diff)), 2)
        self.assertEqual(len(self.check("Kernel/new.patch", added)), 2)
    def test_exemptions_cover_listed_files_only(self):
        maliit = "packages/glacier/maliit-framework-qt6/patches/"
        self.assertEqual(self.check(maliit + "0003_fix-stack-smashing.patch", "upstream\n"), [])
        self.assertEqual(len(self.check(maliit + "0024-new.patch", "new\n")), 2)
        self.assertTrue(self.check("LICENSES/new.sh", ""))
        trivial = "packages/glacier/lipstick-qt6/patches/0001-do-not-build-tests.patch"
        self.assertEqual(self.check(trivial, "SPDX-License-Identifier: LGPL-2.1-only\n"), [])
        self.assertEqual(len(self.check(trivial, "no licence\n")), 1)
    def test_every_listed_path_exists(self):
        listed = checks.THIRD_PARTY | checks.LICENCE_TEXTS | checks.LICENCE_ONLY | set(checks.OTHER_LICENCES)
        self.assertEqual(sorted(p for p in listed if not (ROOT / p).is_file()), [])
    def test_the_sidecar_file_is_read_by_exact_path(self):
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            (root / "REUSE.toml").write_text(
                'version = 1\n[[annotations]]\npath = ["a", "b/*"]\n'
                f'SPDX-FileCopyrightText = "{OWNER_LINE}"\nSPDX-License-Identifier = "BSD-3-Clause"\n')
            sidecar = checks.sidecar_notices(root)
        self.assertEqual(sidecar["a"], (OWNER_LINE, "BSD-3-Clause"))
        self.assertNotIn("b/c", sidecar)
class TreeTest(unittest.TestCase):
    def test_only_tracked_files_are_checked(self):
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            subprocess.run(["git", "init", "-q", directory], check=True)
            (root / "tracked").write_text(f"# {OWNER_LINE}\n# {BSD_LINE}\ntrailing \n")
            (root / "untracked").write_text("trailing \n")
            subprocess.run(["git", "-C", directory, "add", "tracked"], check=True)
            self.assertEqual(checks.check_tree(root), ["tracked: line 3: trailing whitespace"])


if __name__ == "__main__":
    unittest.main()
