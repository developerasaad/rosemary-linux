# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
"""Run from the repository root: python3 -m unittest discover -s Tests"""
import base64
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "Installer"))
sys.dont_write_bytecode = True
import guards  # noqa: E402

PROVISION = ROOT / "Devices/Xiaomi/Rosemary/Configuration/usr/sbin/rosemary-provision-key"
# The wire format of an ed25519 public key: type name, then 32 key bytes.
BLOB = base64.b64encode(b"\0\0\0\x0bssh-ed25519\0\0\0\x20" + bytes(range(32)))
KEY = b"ssh-ed25519 " + BLOB

PLAN = """Reading package lists...
The following packages will be REMOVED:
  old-device
Inst new-device (1.1 local [all])
Remv old-device:arm64 [1.0]
Conf new-device (1.1 local [all])
0 upgraded, 1 newly installed, 1 to remove and 3 not upgraded.
"""


class PartitionTest(unittest.TestCase):
    def test_only_listed_partitions_are_written(self):
        writable = ["boot_a", "userdata"]
        for name in writable:
            self.assertTrue(guards.partition_allowed(name, writable))
        for name in ["boot_b", "boot", "BOOT_A", "boot_a ", "userdata\n", "", "../boot_a"]:
            with self.subTest(name=name):
                self.assertFalse(guards.partition_allowed(name, writable))

    def test_protected_partitions_are_refused_even_when_listed(self):
        for name in ["preloader_a", "preloader_raw_b", "lk_a", "lk_b", "tee_a", "nvram", "nvdata",
                     "nvcfg", "persist", "proinfo", "protect1", "protect2", "seccfg", "sec1", "efuse",
                     "otp", "md1img_a", "sda", "sdc"]:
            with self.subTest(name=name):
                self.assertFalse(guards.partition_allowed(name, [name]))


class RemovalTest(unittest.TestCase):
    def test_only_declared_removals_pass(self):
        self.assertEqual(guards.undeclared_removals(PLAN, []), ["old-device"])
        self.assertEqual(guards.undeclared_removals(PLAN, ["old"]), ["old-device"])
        self.assertEqual(guards.undeclared_removals(PLAN, ["old-device"]), [])

    def test_unreadable_plans_are_refused(self):
        summary = "0 upgraded, 0 newly installed, 0 to remove and 0 not upgraded.\n"
        for text in ["", "E: Unable to locate package x\n", PLAN.rsplit("\n", 2)[0],
                     "Remv a [1]\n" + summary, "Remv ?\n" + summary, summary + summary]:
            with self.subTest(text=text), self.assertRaises(ValueError):
                guards.undeclared_removals(text, ["a"])

    def test_kernels_and_unsupplied_packages_affect_the_boot_image(self):
        plan = ("Inst linux-image-1-x (2 local [arm64])\nInst dep (1 Debian [arm64])\n"
                "Inst new-device [1.0] (1.1 local [all])\n"
                "1 upgraded, 2 newly installed, 0 to remove and 0 not upgraded.\n")
        supplied = ["linux-image-1-x", "new-device"]
        self.assertEqual(guards.boot_affecting(plan, supplied), ["dep", "linux-image-1-x"])

    def test_the_command_line_fails_closed(self):
        def run(text, *args):
            return subprocess.run([sys.executable, "-B", str(ROOT / "Installer/guards.py"), *args],
                                  input=text, text=True, capture_output=True).returncode
        self.assertEqual(run(PLAN, "removals", "--declared", "old-device"), 0)
        self.assertEqual(run(PLAN, "removals"), 1)
        self.assertEqual(run("", "removals"), 2)
        self.assertEqual(run("", "partition", "boot_a", "boot_a"), 0)
        self.assertEqual(run("", "partition", "nvram", "nvram"), 1)
        self.assertNotEqual(run("", "partition", "boot_a"), 0)

    @unittest.skipUnless(shutil.which("apt-get") and shutil.which("git"), "needs apt")
    def test_the_output_of_apt_is_understood(self):
        def simulate(*args):
            return subprocess.run(["apt-get", "-s", *args], check=True, capture_output=True, text=True,
                                  env={"LC_ALL": "C", "PATH": "/usr/sbin:/usr/bin:/sbin:/bin"}).stdout
        self.assertIn("git", guards.parse_plan(simulate("remove", "git"))[1])
        self.assertIn("git", guards.parse_plan(simulate("purge", "git"))[1])
        self.assertEqual(guards.parse_plan(simulate("install", "git")), ([], []))


class ProvisionKeyTest(unittest.TestCase):
    def provision(self, data, existing=None):
        """(reply, content of authorized_keys or None)."""
        with tempfile.TemporaryDirectory() as directory:
            target = pathlib.Path(directory, ".ssh/authorized_keys")
            if existing is not None:
                target.parent.mkdir()
                target.write_bytes(existing)
            result = subprocess.run(["sh", str(PROVISION), str(target)], input=data, capture_output=True)
            content = target.read_bytes() if target.exists() else None
            self.assertEqual(result.returncode == 0, result.stdout == b"ok\n", result)
            if content is not None and existing is None:
                self.assertEqual(target.stat().st_mode & 0o777, 0o600)
                self.assertEqual([p.name for p in target.parent.iterdir()], [target.name])
            return result.stdout, content

    def test_one_key_line_is_accepted(self):
        for data in [KEY, KEY + b"\n", KEY + b" owner@mac\n", KEY + b" a comment with spaces"]:
            with self.subTest(data=data):
                self.assertEqual(self.provision(data), (b"ok\n", data.rstrip(b"\n") + b"\n"))

    def test_anything_else_changes_nothing(self):
        for data in [b"", b"\n", KEY + b"\n\n", KEY + b"\n" + KEY + b"\n", b"\n" + KEY, KEY + b"\r\n",
                     KEY + b"\0", b"\0" + KEY, b'command="x" ' + KEY, b" " + KEY, KEY[:-1], KEY + b"A",
                     b"ssh-rsa " + BLOB, b"ssh-ed25519 " + BLOB[::-1], KEY + b" " + b"x" * 1024,
                     KEY + " café".encode()]:
            with self.subTest(data=data[:90]):
                reply, content = self.provision(data)
                self.assertTrue(reply.startswith(b"refused: "), reply)
                self.assertIsNone(content)

    def test_an_existing_file_is_never_replaced(self):
        for existing in [b"", b"ssh-ed25519 other\n"]:
            self.assertEqual(self.provision(KEY, existing)[1], existing)


if __name__ == "__main__":
    unittest.main()
