#!/usr/bin/env python3
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
"""vetrio.py ARCHIVE OUTPUT: copy the part of a Vetrio release that Veyrune uses
into OUTPUT, byte for byte, with Vetrio's licence and notices, and write:

index.tsv   what System/Icons reads, made from the release's catalogue and its
            Linux name map
SHA256SUMS  the catalogue's checksum of every copied icon
"""

import hashlib
import json
import pathlib
import sys
import zipfile

# Families whose icons stand for applications and system objects. They are shown
# as they are, at the sizes below.
FAMILIES = ("application", "device", "document", "folder", "settings", "system-object")
# The generic icon, for what nothing else resolves.
GENERIC_NAME = "application-x-executable"
GENERIC_ID = "document/executable"
# Status and action symbols of the shell, drawn in a colour of its choice.
SYMBOLS = (
    "action/add", "action/copy", "action/cut", "action/delete", "action/delete-permanently",
    "action/duplicate", "action/eject", "action/empty-trash", "action/info", "action/lock",
    "action/more", "action/move", "action/new-file", "action/new-folder", "action/open-with",
    "action/paste", "action/pause", "action/play", "action/power", "action/refresh",
    "action/rename", "action/restart", "action/restore-from-trash", "action/search",
    "action/select-all", "action/sort-asc", "action/sort-desc", "action/view-grid",
    "action/view-list", "status/battery", "status/bluetooth", "status/brightness",
    "status/flashlight", "status/volume", "status/wifi",
)
# Raster sizes. Where an appearance has none of the largest, its vector file is
# taken too: that is every small optical size and most dark appearances.
SIZES = (128, 256)
NOTICES = (
    "LICENSE", "NOTICE", "THIRD_PARTY_NOTICES.md", "COMMERCIAL_LICENSE.md", "CONTRIBUTOR_GRANT.md",
    "CONTRIBUTING.md", "README.md", "docs/licensing.md", "docs/dependencies.md",
)


def variant(artifact):
    return (artifact["iconId"], artifact["state"], artifact["appearance"], artifact["opticalSize"])


def select(artifacts):
    """The artifacts that the package carries."""
    largest = {variant(a) for a in artifacts if a["format"] == "png" and a["width"] == max(SIZES)}
    chosen = []
    for artifact in artifacts:
        icon = artifact["iconId"]
        kind = artifact["format"]
        if artifact["rtl"]:
            continue
        if icon.split("/")[0] in FAMILIES or icon == GENERIC_ID:
            if (kind == "png" and artifact["width"] in SIZES) or (
                    kind == "svg" and variant(artifact) not in largest):
                chosen.append(artifact)
        elif icon in SYMBOLS and kind == "svg" and artifact["appearance"] == "default":
            chosen.append(artifact)
    return chosen


def index(version, catalogue, mappings, chosen):
    """The lines of index.tsv."""
    lines = [
        f"# Made by Build/Packages/vetrio.py from catalogue.json and compatibility/linux-names.json of",
        f"# Vetrio {version}: a reduced form of that data, under the Vetrio Community License 1.0 (LICENSE).",
    ]
    states = {}
    for artifact in chosen:
        icon = artifact["iconId"]
        states.setdefault(icon, set()).add(artifact["state"])
        width = artifact["width"] if artifact["format"] == "png" else 0
        lines.append("\t".join(("icon", icon, artifact["state"] or "-", artifact["appearance"],
                                artifact["opticalSize"] or "-", str(width), artifact["path"])))
    for icon in catalogue["icons"]:
        if icon["id"] in states and icon["defaultState"]:
            lines.append("\t".join(("default", icon["id"], icon["defaultState"])))
    defaults = {icon["id"]: icon["defaultState"] for icon in catalogue["icons"]}
    for name, target in sorted(mappings.items()):
        icon, state = (target, None) if isinstance(target, str) else (target["id"], target.get("state"))
        # A symbol is no application icon, so only the families above are named.
        if icon.split("/")[0] not in FAMILIES and icon != GENERIC_ID:
            continue
        if (state or defaults.get(icon)) not in states.get(icon, ()):
            continue
        lines.append("\t".join(("name", name, icon, state or "-")))
    missing = [icon for icon in (*SYMBOLS, GENERIC_ID) if icon not in states]
    if missing:
        raise SystemExit(f"the release lacks {', '.join(missing)}")
    if not any(line.startswith(f"name\t{GENERIC_NAME}\t{GENERIC_ID}\t") for line in lines):
        raise SystemExit(f"the release does not map {GENERIC_NAME} to {GENERIC_ID}")
    if any(line.count("\t") > 6 or "\n" in line for line in lines):
        raise SystemExit("a field has a tab or a newline")
    return lines


def main(archive, output, version):
    output = pathlib.Path(output)
    output.mkdir(parents=True)
    with zipfile.ZipFile(archive) as release:
        def copy(name):
            data = release.read(name)
            path = pathlib.PurePosixPath(name)
            if path.is_absolute() or ".." in path.parts:
                raise SystemExit(f"unsafe path in the release: {name}")
            target = output / path
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(data)
            return data

        catalogue = json.loads(release.read("catalogue.json"))
        mappings = json.loads(release.read("compatibility/linux-names.json"))["mappings"]
        chosen = select(catalogue["artifacts"])
        sums = []
        for artifact in chosen:
            if hashlib.sha256(copy(artifact["path"])).hexdigest() != artifact["sha256"]:
                raise SystemExit(f"{artifact['path']} does not match the catalogue")
            sums.append(f"{artifact['sha256']}  {artifact['path']}")
        for name in NOTICES:
            copy(name)
    (output / "index.tsv").write_text("\n".join(index(version, catalogue, mappings, chosen)) + "\n", "utf-8")
    (output / "SHA256SUMS").write_text("\n".join(sums) + "\n", "utf-8")
    print(f"vetrio: {len(chosen)} icon files")


if __name__ == "__main__":
    if len(sys.argv) != 4:
        print(__doc__, file=sys.stderr)
        sys.exit(2)
    main(*sys.argv[1:])
