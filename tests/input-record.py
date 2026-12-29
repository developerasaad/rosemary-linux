#!/usr/bin/env python3
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause

"""Record key and touch events from all input devices: input-record.py SECONDS."""
import glob
import os
import select
import struct
import sys
import time

FORMAT = "llHHi"
SIZE = struct.calcsize(FORMAT)
devices = {}
for node in glob.glob("/dev/input/event*"):
    name = open("/sys/class/input/%s/device/name" % os.path.basename(node)).read().strip()
    devices[os.open(node, os.O_RDONLY | os.O_NONBLOCK)] = name

end = time.monotonic() + int(sys.argv[1])
while time.monotonic() < end:
    for fd in select.select(list(devices), [], [], 1)[0]:
        data = os.read(fd, SIZE * 64)
        for offset in range(0, len(data), SIZE):
            sec, usec, etype, code, value = struct.unpack_from(FORMAT, data, offset)
            # EV_KEY, or EV_ABS multitouch X (53), Y (54), tracking id (57)
            if etype == 1 or (etype == 3 and code in (53, 54, 57)):
                print("%d.%06d|%s|%d|%d|%d" % (sec, usec, devices[fd], etype, code, value), flush=True)
