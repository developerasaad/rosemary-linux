#!/usr/bin/env python3
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause

"""Inject taps into the touchscreen: tap.py X,Y [X,Y ...] in panel (portrait) pixels."""
import glob
import os
import struct
import sys
import time


def touchscreen():
    for path in glob.glob("/sys/class/input/event*/device/name"):
        if open(path).read().strip() == "ft3418_ts":
            return "/dev/input/" + path.split("/")[4]
    raise SystemExit("touchscreen not found")


fd = os.open(touchscreen(), os.O_WRONLY)


def emit(etype, code, value):
    os.write(fd, struct.pack("llHHi", 0, 0, etype, code, value))


for index, point in enumerate(sys.argv[1:]):
    x, y = map(int, point.split(","))
    emit(3, 47, 0)            # ABS_MT_SLOT
    emit(3, 57, 1000 + index) # ABS_MT_TRACKING_ID
    emit(3, 53, x)
    emit(3, 54, y)
    emit(1, 330, 1)           # BTN_TOUCH
    emit(3, 0, x)
    emit(3, 1, y)
    emit(0, 0, 0)
    time.sleep(0.12)
    emit(3, 57, -1)
    emit(1, 330, 0)
    emit(0, 0, 0)
    time.sleep(0.5)
