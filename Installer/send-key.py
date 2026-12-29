#!/usr/bin/env python3
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
"""send-key.py HOST PORT < KEY.pub: send a public key to the provisioning socket.

Exits 0 if the device accepted the key, 1 if it refused and 2 if nothing
answered. The end of the input is marked by closing the sending direction, which
the macOS nc does not do.
"""
import socket
import sys


def main(argv):
    if len(argv) != 3:
        print("usage: send-key.py HOST PORT < KEY.pub", file=sys.stderr)
        return 2
    key = sys.stdin.buffer.read()
    reply = b""
    try:
        with socket.create_connection((argv[1], int(argv[2])), timeout=10) as link:
            link.sendall(key)
            link.shutdown(socket.SHUT_WR)
            while data := link.recv(1024):
                reply += data
    except OSError as error:
        print(f"{argv[1]}:{argv[2]}: {error}", file=sys.stderr)
        return 2
    if reply.strip() == b"ok":
        return 0
    print(reply.decode("utf-8", "replace").strip() or "no reply", file=sys.stderr)
    return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
