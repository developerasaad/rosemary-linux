#!/usr/bin/env python3
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause

"""Inject touches: tap.py X,Y [X1,Y1:X2,Y2 ...] in panel (portrait) pixels.
A pair joined by a colon is a swipe."""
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


def move(x, y):
    emit(3, 53, x)
    emit(3, 54, y)
    emit(3, 0, x)
    emit(3, 1, y)


for index, stroke in enumerate(sys.argv[1:]):
    points = [tuple(map(int, p.split(","))) for p in stroke.split(":")]
    emit(3, 47, 0)            # ABS_MT_SLOT
    emit(3, 57, 1000 + index) # ABS_MT_TRACKING_ID
    emit(1, 330, 1)           # BTN_TOUCH
    move(*points[0])
    emit(0, 0, 0)
    for (x1, y1), (x2, y2) in zip(points, points[1:]):
        for step in range(1, 21):
            time.sleep(0.012)
            move(x1 + (x2 - x1) * step // 20, y1 + (y2 - y1) * step // 20)
            emit(0, 0, 0)
    time.sleep(0.12 if len(points) == 1 else 0.02)
    emit(3, 57, -1)
    emit(1, 330, 0)
    emit(0, 0, 0)
    time.sleep(0.5)
