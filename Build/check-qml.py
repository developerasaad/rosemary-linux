#!/usr/bin/python3
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause

"""check-qml.py PACKAGE...: every QML module imported by the installed files of
PACKAGE... must be installed, or be registered from C++ by the program itself."""
import glob
import os
import re
import subprocess
import sys

QML = glob.glob("/usr/lib/*/qt6/qml")[0]

# Registered with qmlRegisterType() by the importing program or its library.
BUILTIN = {
    "org.nemomobile.glacier",  # glacier-home
    "org.nemomobile.glacier.settings",  # glacier-settings
    "org.nemomobile.glacier.settings.vpn",  # glacier-settings VPN plugin
    "org.nemomobile.lipstick",  # liblipstick
    "com.meego.maliitquick",  # maliit-server
}

files = []
for package in sys.argv[1:]:
    listing = subprocess.run(["dpkg", "-L", package], capture_output=True, text=True, check=True)
    files += [f for f in listing.stdout.splitlines() if f.endswith((".qml", ".js")) and os.path.isfile(f)]

missing = {}
for path in files:
    with open(path, encoding="utf-8", errors="replace") as handle:
        for line in handle:
            match = re.match(r'^\s*(?:\.)?import\s+([A-Za-z][\w.]*)', line)
            if not match:
                continue
            module = match.group(1)
            if module in BUILTIN:
                continue
            base = module.replace(".", "/")
            candidates = [os.path.join(QML, base)] + glob.glob(os.path.join(QML, base + ".*"))
            if not any(os.path.isfile(os.path.join(c, "qmldir")) for c in candidates):
                missing.setdefault(module, path)

for module, path in sorted(missing.items()):
    print(f"missing QML module {module}, imported by {path}", file=sys.stderr)
print(f"checked {len(files)} QML and JavaScript files")
sys.exit(1 if missing else 0)
