#!/usr/bin/env python3
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
"""The decisions that protect the phone. They read their arguments and standard
input only, and refuse whatever they cannot interpret.

guards.py removals [--declared PACKAGE]...   plan of `apt-get -s` on stdin;
                                             fails on an undeclared removal
guards.py boot [--supplied PACKAGE]...       plan on stdin; fails if installing
                                             it can rebuild the boot image
guards.py partition NAME WRITABLE...         fails unless NAME may be written
"""
import argparse
import re
import sys

# Bootloader, modem calibration, identity and factory data. Refused even if a
# device profile lists them as writable.
PROTECTED = re.compile(
    r"preloader\w*|(lk|tee|gz|scp|sspm|spmfw|md1img|md_udc|nvram|nvdata|nvcfg|persist|proinfo"
    r"|protect|seccfg|sec|efuse|otp|frp|flashinfo|para|boot_para|sd[a-z])[0-9]?(_[ab])?")
PARTITION = re.compile(r"[a-z0-9_]+")
# The last line of an apt-get simulation, in the C locale.
SUMMARY = re.compile(
    r"(\d+) upgraded, (\d+) newly installed, (?:(\d+) reinstalled, )?(?:(\d+) downgraded, )?"
    r"(\d+) to remove and \d+ not upgraded\.")
ACTION = re.compile(r"(Inst|Remv|Purg) ([a-z0-9][a-z0-9+.-]*)(?::[a-z0-9-]+)?(?: .*)?")


def partition_allowed(name, writable):
    """Whether NAME may be written, given the device profile's writable list."""
    return bool(PARTITION.fullmatch(name)) and name in writable and not PROTECTED.fullmatch(name)


def parse_plan(text):
    """(installed, removed) package names of an `apt-get -s` run.

    Raises ValueError if the text is not a complete plan: cut inside a line, no
    summary line, or action lines that do not add up to it.
    """
    # A cut inside a line can shorten a package name to a declared one.
    if not text.endswith("\n"):
        raise ValueError("not a complete apt-get simulation: the last line is cut off")
    summaries, installed, removed = [], [], []
    for line in text.split("\n"):
        if found := SUMMARY.fullmatch(line):
            summaries.append([int(n or 0) for n in found.groups()])
        elif line.startswith(("Inst ", "Remv ", "Purg ")):
            action = ACTION.fullmatch(line)
            if not action:
                raise ValueError(f"cannot read the plan line {line!r}")
            (installed if action[1] == "Inst" else removed).append(action[2])
    if len(summaries) != 1:
        raise ValueError("not a complete apt-get simulation: expected one summary line")
    *installs, removals = summaries[0]
    if len(installed) != sum(installs) or len(removed) != removals:
        raise ValueError("the plan lines do not match its summary")
    return installed, removed


def undeclared_removals(text, declared):
    """Packages the plan removes that are not in the declared list."""
    return sorted(set(parse_plan(text)[1]) - set(declared))


def boot_affecting(text, supplied):
    """Packages whose installation can rebuild the boot image: kernels, and any
    package that was not supplied, since its triggers are unknown."""
    installed = parse_plan(text)[0]
    return sorted({name for name in installed if name.startswith("linux-image") or name not in supplied})


def main(argv):
    # NAME and WRITABLE are data. argparse would read "-h" as an option and "--"
    # as a separator, and so permit a name that is not listed.
    if argv[1:2] == ["partition"]:
        if len(argv) < 4:
            print("usage: guards.py partition NAME WRITABLE...", file=sys.stderr)
            return 2
        name, writable = argv[2], argv[3:]
        if partition_allowed(name, writable):
            return 0
        print(f"refusing to write partition {name!r}", file=sys.stderr)
        return 1
    # Exit status 0 means "allowed", so there is no help option: it exits 0.
    options = {"add_help": False, "allow_abbrev": False}
    parser = argparse.ArgumentParser(prog="guards.py", **options)
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("removals", **options).add_argument("--declared", action="append", default=[])
    commands.add_parser("boot", **options).add_argument("--supplied", action="append", default=[])
    args = parser.parse_args(argv[1:])
    text = sys.stdin.buffer.read().decode("utf-8", "replace")
    try:
        if args.command == "removals":
            found, why = undeclared_removals(text, args.declared), "removes undeclared packages"
        else:
            found, why = boot_affecting(text, args.supplied), "can rebuild the boot image"
    except ValueError as error:
        print(f"refusing: {error}", file=sys.stderr)
        return 2
    if found:
        print(f"the plan {why}: {' '.join(found)}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.dont_write_bytecode = True
    sys.exit(main(sys.argv))
