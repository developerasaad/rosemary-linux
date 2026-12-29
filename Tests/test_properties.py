# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
"""Property tests of the deployment guards. Run from the repository root:
python3 -m unittest discover -s Tests

Needs Hypothesis (Debian's python3-hypothesis). It is imported unconditionally,
so that a run without it fails instead of skipping these tests.

Every guard is run as its callers run it, as a command.
"""
import base64
import binascii
import os
import pathlib
import subprocess
import sys
import tempfile
import unittest

from hypothesis import example, given, settings
from hypothesis import strategies as st

ROOT = pathlib.Path(__file__).resolve().parent.parent
GUARDS = ROOT / "Installer/guards.py"
PROVISION = ROOT / "Devices/Xiaomi/Rosemary/Configuration/usr/sbin/rosemary-provision-key"
PROPERTY = settings(max_examples=200, deadline=None, database=None, print_blob=True)


def guard(*args, stdin=b""):
    """The exit status of guards.py: 0 means that the operation is allowed."""
    return subprocess.run([sys.executable, "-B", str(GUARDS), *args], input=stdin,
                          capture_output=True).returncode


# Property 2. The expected answer is worked out by decoding the key, not by the
# script's pattern.
HEADER = b"\0\0\0\x0bssh-ed25519\0\0\0\x20"
LIMIT = 1024


def is_one_key_line(data):
    if len(data) > LIMIT:
        return False
    fields = data.removesuffix(b"\n").split(b" ", 2)
    if len(fields) < 2 or fields[0] != b"ssh-ed25519" or not all(0x20 <= b <= 0x7e for b in b"".join(fields)):
        return False
    try:
        blob = base64.b64decode(fields[1], validate=True)
    except binascii.Error:
        return False
    return base64.b64encode(blob) == fields[1] and len(blob) == len(HEADER) + 32 and blob.startswith(HEADER)


PRINTABLE = st.text(st.characters(min_codepoint=0x20, max_codepoint=0x7e), max_size=40).map(str.encode)
KEY_LINE = st.builds(
    lambda key, comment, end: b"ssh-ed25519 " + base64.b64encode(HEADER + key) + comment + end,
    st.binary(min_size=32, max_size=32),
    st.one_of(st.just(b""), PRINTABLE.map(lambda text: b" " + text),
              # Around the length limit: a line without a newline is 81 bytes plus this.
              st.integers(930, 960).map(lambda n: b" " + b"x" * n)),
    st.sampled_from([b"", b"\n"]))


@st.composite
def damaged_key_lines(draw):
    """A key line with one splice: bytes removed, added or replaced anywhere."""
    line = draw(KEY_LINE)
    start = draw(st.one_of(st.integers(0, min(len(line), 40)), st.integers(0, len(line))))
    cut = draw(st.integers(0, 3))
    junk = draw(st.one_of(
        st.binary(max_size=3),
        st.sampled_from([b"\n", b"\r", b"\0", b" ", b"A", b"=", b"\t", b"\xc3\xa9", b'command="x" ',
                         b"ssh-rsa ", b"\nssh-ed25519 AAAA"])))
    return line[:start] + junk + line[start + cut:]


INPUTS = st.one_of(KEY_LINE, damaged_key_lines(), st.binary(max_size=LIMIT + 100),
                   st.builds(lambda a, b: a + b, KEY_LINE, KEY_LINE))


# Property 3.
NAMES = st.one_of(
    st.sampled_from(["a", "ab", "old", "old-device", "libc6", "libstdc++6", "x.y", "linux-image-1-x"]),
    st.from_regex(r"[a-z0-9][a-z0-9+.-]{0,8}", fullmatch=True))
REMOVAL = st.tuples(st.sampled_from(["Remv", "Purg"]), NAMES, st.sampled_from(["", ":arm64", ":armhf"]),
                    st.sampled_from(["", " [1.0]", " [1.0] [other:arm64 ]"]))
NOISE = st.lists(st.sampled_from(["Reading package lists...", "The following packages will be REMOVED:",
                                  "  old-device", "N: a note", "E: an error", ""]), max_size=4)


@st.composite
def deployments(draw):
    """(plan, removed, declared, intact): an apt-get simulation, possibly damaged,
    the packages it really removes and the declared list."""
    removals = draw(st.lists(REMOVAL, max_size=4))
    installs = draw(st.lists(NAMES, max_size=3))
    upgraded = draw(st.integers(0, len(installs)))
    removed = [name for _, name, _, _ in removals]
    actions = [f"{verb} {name}{arch}{rest}" for verb, name, arch, rest in removals]
    actions += [f"{verb} {name} (2 local [arm64])" for name in installs for verb in ("Inst", "Conf")]
    actions = draw(st.permutations(actions))
    damage = draw(st.sampled_from(["none", "none", "none", "cut", "drop a line", "repeat a line",
                                   "wrong count"]))
    count = len(removals)
    if damage == "wrong count":
        count = draw(st.integers(0, 6).filter(lambda n: n != len(removals)))
    summary = (f"{upgraded} upgraded, {len(installs) - upgraded} newly installed, "
               f"{count} to remove and {draw(st.integers(0, 9))} not upgraded.")
    # APT prints the summary before the actions; the parser does not rely on that.
    lines = draw(NOISE) + ([summary] + actions if draw(st.booleans()) else actions + [summary])
    if damage in ("drop a line", "repeat a line"):
        index = draw(st.integers(0, len(lines) - 1))
        lines[index:index + 1] = [] if damage == "drop a line" else [lines[index]] * 2
    plan = "".join(line + "\n" for line in lines)
    if damage == "cut":
        plan = plan[:draw(st.integers(0, len(plan) - 1))]
    # Declare some of the removed names, or only the beginning of one.
    declared = draw(st.lists(NAMES, max_size=3))
    for name in removed:
        kind = draw(st.sampled_from(["whole", "whole", "whole", "part", "no"]))
        if kind != "no":
            declared.append(name if kind == "whole" else name[:draw(st.integers(1, len(name)))])
    return plan, removed, declared, damage == "none"


# Property 4. The partition table of the phone, divided by requirement 9.6.
PROTECTED = frozenset("""
    preloader_a preloader_b preloader_raw_a preloader_raw_b lk_a lk_b tee_a tee_b gz_a gz_b
    scp_a scp_b sspm_a sspm_b spmfw_a spmfw_b md1img_a md1img_b md_udc nvram nvdata nvcfg persist
    proinfo protect1 protect2 seccfg sec1 efuse otp frp flashinfo para boot_para sda sdb sdc
    """.split())
OTHERS = frozenset("""
    audio_dsp_a audio_dsp_b blk1 boot_a boot_b cam_vpu1_a cam_vpu1_b cam_vpu2_a cam_vpu2_b
    cam_vpu3_a cam_vpu3_b countrycode cust dtbo_a dtbo_b expdb ffu gsort logo metadata misc rescue
    super userdata vbmeta_a vbmeta_b vbmeta_system_a vbmeta_system_b vbmeta_vendor_a
    vbmeta_vendor_b vendor_boot_a vendor_boot_b
    """.split())
ARGUMENT = st.characters(exclude_characters="\0", exclude_categories=["Cs"])
PARTITION_NAMES = st.one_of(
    st.sampled_from(sorted(PROTECTED)),
    st.sampled_from(sorted(OTHERS)),
    st.builds(lambda name, extra: name + extra, st.sampled_from(sorted(PROTECTED | OTHERS)),
              st.sampled_from(["\n", " ", "_a", "0", "*", "/.."])),
    st.sampled_from(sorted(PROTECTED | OTHERS)).map(str.upper),
    st.sampled_from(["", "-h", "--help", "--he", "--", "-x", "boot*", "../boot_a"]),
    st.text(ARGUMENT, max_size=12))


@st.composite
def partition_requests(draw):
    """(name, writable): the name is listed in about half of the requests."""
    name = draw(PARTITION_NAMES)
    writable = draw(st.lists(PARTITION_NAMES, max_size=4))
    if draw(st.booleans()) or not writable:
        writable.insert(draw(st.integers(0, len(writable))), name)
    return name, writable


class DeploymentGuardProperties(unittest.TestCase):
    @PROPERTY
    @given(data=INPUTS, existing=st.one_of(st.none(), st.none(), st.none(), st.binary(max_size=100)))
    def test_provisioning_accepts_one_well_formed_key(self, data, existing):
        """Feature: veyrune-system, Property 2: Provisioning accepts one well-formed key

        **Validates: Requirements 8.4**
        """
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            (root / "tmp").mkdir()
            target = root / "home/.ssh/authorized_keys"
            if existing is not None:
                target.parent.mkdir(parents=True)
                target.write_bytes(existing)

            def tree():
                return {str(path.relative_to(root)): path.read_bytes() if path.is_file() else None
                        for path in root.rglob("*")}

            before = tree()
            result = subprocess.run(["sh", str(PROVISION), str(target)], input=data, capture_output=True,
                                    env={**os.environ, "TMPDIR": str(root / "tmp")})
            if existing is None and is_one_key_line(data):
                self.assertEqual((result.returncode, result.stdout), (0, b"ok\n"), result)
                self.assertEqual(tree(), {**before, "home": None, "home/.ssh": None,
                                          "home/.ssh/authorized_keys": data.removesuffix(b"\n") + b"\n"})
                self.assertEqual(target.stat().st_mode & 0o777, 0o600)
            else:
                self.assertNotEqual(result.returncode, 0, result)
                self.assertTrue(result.stdout.startswith(b"refused: "), result)
                self.assertEqual(tree(), before)

    @PROPERTY
    @given(deployment=deployments())
    # Cut inside "Remv old-device": what is left names a declared package.
    @example(deployment=("0 upgraded, 0 newly installed, 1 to remove and 0 not upgraded.\nRemv old",
                         ["old-device"], ["old"], False))
    def test_deployment_removes_only_declared_packages(self, deployment):
        """Feature: veyrune-system, Property 3: Deployment removes only declared packages

        **Validates: Requirements 9.3**
        """
        plan, removed, declared, intact = deployment
        arguments = [argument for name in declared for argument in ("--declared", name)]
        status = guard("removals", *arguments, stdin=plan.encode())
        undeclared = set(removed) - set(declared)
        if status == 0:
            self.assertEqual(undeclared, set())
        if intact:
            self.assertEqual(status, 1 if undeclared else 0)

    @PROPERTY
    @given(request=partition_requests())
    # These exited 0, which the callers read as "may be written".
    @example(request=("nvram", ["nvram", "-h"]))
    @example(request=("-h", ["boot_a"]))
    @example(request=("--", ["boot_a", "boot_a"]))
    def test_flashing_writes_only_permitted_partitions(self, request):
        """Feature: veyrune-system, Property 4: Flashing writes only permitted partitions

        **Validates: Requirements 9.5, 9.6**
        """
        name, writable = request
        allowed = guard("partition", name, *writable) == 0
        if allowed:
            self.assertIn(name, writable)
            self.assertNotIn(name, PROTECTED)
        if name in PROTECTED | OTHERS:
            self.assertEqual(allowed, name in writable and name not in PROTECTED)


if __name__ == "__main__":
    unittest.main()
