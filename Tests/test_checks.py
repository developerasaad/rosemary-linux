# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause

"""Run from the repository root: python3 -m unittest discover -s Tests"""
import gzip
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



class LayerTest(unittest.TestCase):
    def test_toolkit_does_not_use_components(self):
        errors = checks.check_layers("System/Interface/Toolkit/View.h",
                                     b'#include "Interface/Components/Controls.h"\n')
        self.assertEqual(len(errors), 1)

    def test_generic_components_do_not_use_system_components(self):
        errors = checks.check_layers("System/Interface/Components/Dialogs.cpp",
                                     b'#include "Interface/Components/StatusBar.h"\n')
        self.assertEqual(len(errors), 1)

    def test_interface_does_not_link_applications(self):
        errors = checks.check_layers("System/Interface/Presentation.cpp",
                                     b'#include "Applications/Settings/Settings.h"\n')
        self.assertEqual(len(errors), 1)

    def test_core_uses_services_but_not_graphics(self):
        self.assertEqual(checks.check_layers("System/Core/Core.cpp",
                                             b'#include "Services/Power/Login.h"\n'), [])
        self.assertEqual(len(checks.check_layers("System/Core/Core.cpp",
                                                 b'#include "Graphics/Compositor/Compositor.h"\n')),
                         1)
        self.assertEqual(len(checks.check_layers("System/Core/Core.cpp",
                                                 b'#include "Interface/Presentation.h"\n')), 1)

    def test_composition_root_links_everything(self):
        self.assertEqual(checks.check_layers("System/Core/Main.cpp",
                                             b'#include "Applications/Terminal/TerminalView.h"\n'),
                         [])

    def test_applications_use_the_toolkit_and_context(self):
        self.assertEqual(checks.check_layers(
            "Applications/Settings/Settings.cpp",
            b'#include "Interface/Toolkit/View.h"\n#include "Interface/Presentation/Context.h"\n'),
            [])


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
                self.assertTrue(checks.check_boundary("System/Interface/Screens/Home/Home.cpp", text))
        self.assertTrue(checks.check_boundary("Base/Packages/rosemary.list", b""))
        self.assertTrue(checks.check_boundary("Packaging/System/debian/rules", b"xiaomi\n"))

    def test_ordinary_words_pass(self):
        text = b"normalize abnormality malicious format1234 devices\n"
        self.assertEqual(checks.check_boundary("System/Interface/Screens/Home/Home.cpp", text), [])

    def test_device_owned_files_may_name_the_device(self):
        for path in ["Devices/Xiaomi/Rosemary/Device.toml", "Build/common.sh",
                     "Packaging/Devices/Rosemary/debian/control"]:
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
        for path in ["Devices/Xiaomi/Rosemary/Firmware.list", "Tests/test_checks.py"]:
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


class RootTest(unittest.TestCase):
    def problems(self, files):
        with tempfile.TemporaryDirectory() as directory:
            for name, data in files.items():
                path = pathlib.Path(directory, name)
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(data)
            return checks.check_root(directory, FIRMWARE)

    def test_locked_accounts_and_public_files_pass(self):
        self.assertEqual(self.problems({
            "etc/shadow": b"root:*:1::::::\nuser:!:1::::::\n", "etc/passwd": b"root:x:0:0::/root:/bin/sh\n",
            "usr/share/doc/key.pem": PRIVATE_KEY}), [])

    def test_keys_passwords_and_private_files_fail(self):
        for name, data in [
            ("etc/shadow", b"root::1::::::\n"), ("etc/shadow", b"user:$6$salt$hash:1::::::\n"),
            ("etc/passwd", b"root::0:0::/root:/bin/sh\n"), ("etc/ssh/ssh_host_rsa_key", b""),
            ("root/.ssh/authorized_keys", b""), ("home/a/notes", PRIVATE_KEY),
            ("etc/NetworkManager/system-connections/home.nmconnection", b""),
            ("usr/lib/firmware/mediatek/mt6785/scp-ext.img", b""),
        ]:
            with self.subTest(name=name, data=data[:12]):
                self.assertTrue(self.problems({name: data}))

    def test_an_empty_tree_fails(self):
        self.assertTrue(self.problems({}))


def cpio(files):
    """A newc archive of regular files."""
    data = b""
    for name, content in [*files.items(), ("TRAILER!!!", b"")]:
        fields = [0, 0o100644, 0, 0, 1, 0, len(content), 0, 0, 0, 0, len(name) + 1, 0]
        data += b"070701" + b"".join(b"%08X" % field for field in fields) + name.encode() + b"\0"
        data += b"\0" * (-len(data) % 4) + content
        data += b"\0" * (-len(data) % 4)
    return data


def boot_image(ramdisk):
    words = {8: 4, 16: len(ramdisk), 36: 2048, 40: 2}
    header = bytearray(2048)
    header[:8] = b"ANDROID!"
    for offset, value in words.items():
        header[offset:offset + 4] = value.to_bytes(4, "little")
    return bytes(header) + b"kern".ljust(2048, b"\0") + ramdisk


class BootImageTest(unittest.TestCase):
    def problems(self, data):
        with tempfile.TemporaryDirectory() as directory:
            path = pathlib.Path(directory, "boot.img")
            path.write_bytes(data)
            return checks.check_bootimg(path, FIRMWARE)

    def test_a_ramdisk_without_keys_passes(self):
        archive = cpio({"etc/passwd": b"root:x:0:0::/root:/bin/sh\n", "init": b"#!/bin/sh\n"})
        for ramdisk in [archive, gzip.compress(archive), cpio({"a": b"b"}) + gzip.compress(archive)]:
            self.assertEqual(self.problems(boot_image(ramdisk)), [])

    def test_keys_and_unreadable_images_fail(self):
        key = gzip.compress(cpio({"root/.ssh/authorized_keys": b"ssh-ed25519 x\n"}))
        for data in [boot_image(key), boot_image(cpio({"a": b""}) + key), boot_image(b"not cpio"),
                     boot_image(cpio({"../a": b""})), b"not an image"]:
            with self.subTest(data=data[-40:]):
                self.assertTrue(self.problems(data))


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
        self.assertTrue(self.check("LICENSES/new.sh", ""))
        small = "Kernel/Mt6785/Patches/0003-ucm-rosemary-fix-headphone-jack-and-speaker-default.patch"
        self.assertEqual(self.check(small, "SPDX-License-Identifier: GPL-2.0-only\n"), [])
        self.assertEqual(len(self.check(small, "no licence\n")), 1)

    def test_every_listed_path_exists(self):
        listed = checks.LICENCE_TEXTS | checks.LICENCE_ONLY | set(checks.OTHER_LICENCES)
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
