#!/usr/bin/env python3
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause

"""manifest.py DEVICE_TOML: check a device profile and print it for the shell.

Each key is printed as SECTION_KEY=value, quoted. Lists are joined with spaces.
kernel.source is relative to the repository root, kernel.defconfig to the kernel
tree, kernel.dtb to its DTB directory, and kernel.fragment and system.firmware
to the directory of DEVICE_TOML.
"""
import pathlib
import shlex
import sys
import tomllib

SCHEMA = {
    "device": {"manufacturer": str, "name": str, "codename": str, "compatible": str,
               "architecture": str},
    "kernel": {"source": str, "defconfig": str, "fragment": str, "dtb": str},
    "boot": {"format": str, "partition": str, "fastboot_product": str, "slot": str,
             "writable": list},
    "system": {"packages": list, "firmware": str, "panel": str, "scale": float,
               "flashlight": str},
}
PATHS = {"kernel.source", "kernel.defconfig", "kernel.fragment", "kernel.dtb", "system.firmware"}


def check(condition, message):
    if not condition:
        raise ValueError(message)


def check_path(path, what):
    pure = pathlib.PurePosixPath(path)
    check(not pure.is_absolute() and ".." not in pure.parts, f"{what}: {path!r} must stay inside")


def check_value(name, value, kind):
    if kind is float and type(value) is int:
        value = float(value)
    check(type(value) is kind, f"{name} must be a {kind.__name__}")
    if kind is str:
        check(value and value.isprintable(), f"{name} must be one non-empty line")
    if kind is list:
        check(value and all(isinstance(v, str) and v.split() == [v] for v in value),
              f"{name} must list words")
    if name in PATHS:
        check_path(value, name)
    return value


def firmware_list(path):
    """The files named by a firmware list, relative to the firmware directory."""
    lines = (line.strip() for line in path.read_text(encoding="utf-8").splitlines())
    files = [line for line in lines if line and not line.startswith("#")]
    check(files, f"{path.name} is empty")
    check(len(files) == len(set(files)), f"{path.name} has duplicate entries")
    for file in files:
        check_path(file, path.name)
    return files


def load(path):
    """Return the profile as a dict of shell variable names to strings."""
    path = pathlib.Path(path)
    with path.open("rb") as handle:
        profile = tomllib.load(handle)
    check(profile.keys() == SCHEMA.keys(), f"sections must be {', '.join(SCHEMA)}")
    variables = {}
    for section, keys in SCHEMA.items():
        table = profile[section]
        check(isinstance(table, dict) and table.keys() == keys.keys(),
              f"[{section}] must have exactly: {', '.join(keys)}")
        for key, kind in keys.items():
            value = check_value(f"{section}.{key}", table[key], kind)
            text = " ".join(value) if kind is list else str(value)
            variables[f"{section}_{key}".upper()] = text
    check(profile["boot"]["partition"] in profile["boot"]["writable"],
          "boot.partition must be in boot.writable")
    firmware_list(path.parent / profile["system"]["firmware"])
    return variables


def main(argv):
    if len(argv) != 2:
        print("usage: manifest.py DEVICE_TOML", file=sys.stderr)
        return 2
    try:
        variables = load(argv[1])
    except (OSError, ValueError) as error:
        print(f"{argv[1]}: {error}", file=sys.stderr)
        return 1
    for name, value in variables.items():
        print(f"{name}={shlex.quote(value)}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
