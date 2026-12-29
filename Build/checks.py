#!/usr/bin/env python3
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause

"""Static checks of the repository and of CI artifacts.

checks.py tree              formatting, device boundary, private files and action
                            pins, over the files tracked by git
checks.py artifacts PATH... no private files inside the artifacts under PATH
"""
import contextlib
import pathlib
import re
import subprocess
import sys
import tarfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "Build"))
import manifest  # noqa: E402

# Shared system source. Device packaging is the one device-specific part of these.
SHARED = ("Base/", "System/", "Resources/", "Toolchain/", "Packaging/")
DEVICE_PACKAGING = "Packaging/veyrune-device-"
DEVICE_NAMES = re.compile(
    r"xiaomi|redmi|rosemary|mediatek|devices/|(?<![a-z])mt\d{4}|(?<![a-z])mali(?![a-z])"
    r"|(?<![a-z])mali-?g\d|panfrost", re.IGNORECASE)

PRIVATE_DIRECTORIES = ("private/", "out/", ".temporary/")
SECRET_NAMES = re.compile(r"authorized_keys|ssh_host_\w+_key(\.pub)?|id_(rsa|ecdsa|ed25519)|\w+_ed25519|account")
SECRETS = [
    ("a private key", re.compile(rb"-----BEGIN [A-Z ]*PRIVATE KEY-----")),
    ("a GitHub token", re.compile(rb"gh[pousr]_[A-Za-z0-9]{36}|github_pat_[A-Za-z0-9_]{60}")),
    ("a password hash", re.compile(rb"\$(1|5|6|y|2[aby])\$[A-Za-z0-9./=,]{4,}\$[A-Za-z0-9./]{20,}")),
]
USES = re.compile(r"^\s*(?:-\s+)?uses:\s*([^\s#]+)", re.MULTILINE)
PINNED = re.compile(r"(\./.*|[^@]+@[0-9a-f]{40})")


def firmware_files(root):
    """Every file named by a device's firmware list, relative to the firmware directory."""
    return {f for path in root.glob("Devices/*/*/Firmware.list") for f in manifest.firmware_list(path)}


def check_format(path, data):
    if path.endswith(".patch"):  # whitespace in a patch is part of the change
        return []
    try:
        text = data.decode("utf-8")
    except UnicodeDecodeError:
        return ["is not UTF-8 text"]
    errors = []
    if "\r" in text:
        errors.append("has carriage returns")
    if text and not text.endswith("\n"):
        errors.append("has no newline at the end")
    errors += [f"line {n}: trailing whitespace"
               for n, line in enumerate(text.split("\n"), 1) if line.rstrip(" \t") != line]
    return errors


def check_boundary(path, data):
    if not path.startswith(SHARED) or path.startswith(DEVICE_PACKAGING):
        return []
    errors = []
    if found := DEVICE_NAMES.search(path):
        errors.append(f"shared source is named after a device: {found[0]!r}")
    for number, line in enumerate(data.decode("utf-8", "replace").split("\n"), 1):
        if found := DEVICE_NAMES.search(line):
            errors.append(f"line {number}: shared source refers to a device: {found[0]!r}")
    return errors


def check_private(path, data, firmware):
    name = path.rsplit("/", 1)[-1]
    errors = []
    if path.startswith(PRIVATE_DIRECTORIES):
        errors.append("is in a private or generated directory")
    if SECRET_NAMES.fullmatch(name) or name.endswith(".img"):
        errors.append("has the name of a private or generated file")
    if name in {f.rsplit("/", 1)[-1] for f in firmware}:
        errors.append("is a firmware or factory record file")
    errors += [f"contains {what}" for what, pattern in SECRETS if pattern.search(data)]
    return errors


def check_actions(path, data):
    if not path.startswith(".github/"):
        return []
    return [f"action is not pinned to a commit: {use}"
            for use in USES.findall(data.decode("utf-8", "replace")) if not PINNED.fullmatch(use)]


def check_tree(root):
    listing = subprocess.run(["git", "-C", str(root), "ls-files", "-z"],
                             check=True, capture_output=True, text=True).stdout
    firmware = firmware_files(root)
    errors = []
    for path in filter(None, listing.split("\0")):
        file = root / path
        if file.is_symlink() or not file.is_file():
            continue
        data = file.read_bytes()
        found = (check_format(path, data) + check_boundary(path, data)
                 + check_private(path, data, firmware) + check_actions(path, data))
        errors += [f"{path}: {error}" for error in found]
    return errors


def private_member(path, firmware):
    """Why a file inside an artifact must not be there, or None."""
    path = path.removeprefix("./").lstrip("/")
    for prefix in ("usr/lib/firmware/", "lib/firmware/"):
        if path.startswith(prefix) and path.removeprefix(prefix) in firmware:
            return "is a firmware or factory record file"
    if path.startswith(("etc/", "root/", "home/")) and SECRET_NAMES.fullmatch(path.rsplit("/", 1)[-1]):
        return "is a key or account file"
    if path.startswith("private/"):
        return "is a private input"
    return None


@contextlib.contextmanager
def archive(path):
    """Yield the tar stream inside a package or tar archive, or None for other files."""
    command = None
    if path.name.endswith(".deb"):
        command = ["dpkg-deb", "--fsys-tarfile", str(path)]
    elif path.name.endswith(".tar.zst"):
        command = ["zstd", "-q", "-dc", str(path)]
    elif not path.name.endswith((".tar", ".tar.gz", ".tar.xz")):
        yield None
        return
    if command is None:
        with tarfile.open(path, "r:*") as tar:
            yield tar
        return
    with subprocess.Popen(command, stdout=subprocess.PIPE) as process:
        with tarfile.open(fileobj=process.stdout, mode="r|") as tar:
            yield tar
        process.stdout.read()
    if process.returncode:
        raise OSError(f"cannot read {path}")


def check_artifacts(paths, firmware):
    errors = []
    files = [f for p in map(pathlib.Path, paths) for f in ([p] if p.is_file() else sorted(p.rglob("*")))
             if f.is_file()]
    if not files:
        return ["no artifacts to check"]
    for file in files:
        name = file.name
        if SECRET_NAMES.fullmatch(name) or name in {f.rsplit("/", 1)[-1] for f in firmware}:
            errors.append(f"{file}: has the name of a private file")
        with archive(file) as tar:
            for member in tar or ():
                if not member.isdir() and (why := private_member(member.name, firmware)):
                    errors.append(f"{file}: {member.name} {why}")
    return errors


def main(argv):
    if argv[1:] == ["tree"]:
        errors = check_tree(ROOT)
    elif len(argv) > 2 and argv[1] == "artifacts":
        errors = check_artifacts(argv[2:], firmware_files(ROOT))
    else:
        print(__doc__, file=sys.stderr)
        return 2
    for error in errors:
        print(error, file=sys.stderr)
    print(f"{argv[1]}: {len(errors)} problem(s)")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.dont_write_bytecode = True
    sys.exit(main(sys.argv))
