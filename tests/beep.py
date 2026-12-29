#!/usr/bin/env python3
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause

"""Write three 0.5 s 880 Hz beeps: beep.py LEVEL_DBFS OUTPUT.wav"""
import math
import struct
import sys
import wave

amp = 32767 * 10 ** (float(sys.argv[1]) / 20)
with wave.open(sys.argv[2], "wb") as w:
    w.setnchannels(2)
    w.setsampwidth(2)
    w.setframerate(48000)
    for _ in range(3):
        for i in range(24000):
            env = min(1.0, i / 480, (24000 - i) / 480)
            v = int(amp * env * math.sin(2 * math.pi * 880 * i / 48000))
            w.writeframes(struct.pack("<hh", v, v))
        w.writeframes(bytes(4 * 12000))
