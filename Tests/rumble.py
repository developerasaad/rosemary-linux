#!/usr/bin/env python3
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause

"""Short FF_RUMBLE pulses on the first force-feedback input device: rumble.py [COUNT]."""
import array
import fcntl
import glob
import os
import struct
import sys
import time

EVIOCSFF = 0x40304580
EV_FF = 0x15
FF_RUMBLE = 0x50


def find_device():
    for path in glob.glob("/sys/class/input/event*/device/capabilities/ff"):
        if open(path).read().strip() != "0":
            return "/dev/input/" + path.split("/")[4]
    raise SystemExit("no force-feedback device")


fd = os.open(find_device(), os.O_RDWR)
# struct ff_effect: type, id, direction, trigger, replay(length, delay), rumble(strong, weak)
effect = array.array("B", struct.pack("HhHHHHH2xHH28x", FF_RUMBLE, -1, 0, 0, 0, 400, 0, 0xC000, 0xC000))
fcntl.ioctl(fd, EVIOCSFF, effect)
effect_id = struct.unpack_from("h", effect, 2)[0]
count = int(sys.argv[1]) if len(sys.argv) > 1 else 3
for _ in range(count):
    os.write(fd, struct.pack("llHHi", 0, 0, EV_FF, effect_id, 1))
    time.sleep(0.9)
print("sent %d pulses" % count)
