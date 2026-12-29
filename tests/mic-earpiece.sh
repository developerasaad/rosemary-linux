#!/bin/sh
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# Run on the phone: record 6 s from the built-in microphones, then play it on the earpiece.
# Vibrates once when recording starts and twice when it ends (needs /tmp/rumble.py).
# Playback peaks are normalised to -20 dBFS with the codec at its minimum volume.
set -eu
uc() { alsaucm -c mt6785_mt6359 set _verb HiFi set "$1" "$2"; }
# Vibration cues: one pulse = speak now, two pulses = move the phone to your ear.
cue() { [ -f /tmp/cue.py ] && python3 /tmp/cue.py "$1" >/dev/null; }
uc _enadev Mic
sleep 5
cue 1
arecord -q -D hw:0,1 -f S32_LE -r 48000 -c 2 -d 6 /tmp/speech.wav
uc _disdev Mic
python3 /tmp/rumble.py 2
cue 2
sleep 4
python3 - <<'E'
import array, math, wave
with wave.open("/tmp/speech.wav") as r:
    a = array.array("i", r.readframes(r.getnframes()))
for c in (0, 1):
    s = a[c::2][24000:]
    mean = sum(s) / len(s)
    rms = math.sqrt(sum((x - mean) ** 2 for x in s) / len(s))
    print("mic channel %d: rms %.1f dBFS, peak %.1f dBFS" % (
        c, 20 * math.log10(rms / 2**31 + 1e-12),
        20 * math.log10(max(abs(x - mean) for x in s) / 2**31 + 1e-12)))
# Use the channel with more signal, drop the settling time, remove the DC offset.
c = max((0, 1), key=lambda i: max(map(abs, a[i::2][24000:])))
s = a[c::2][24000:]
mean = sum(s) / len(s)
peak = max(abs(x - mean) for x in s) or 1
gain = 32767 * 0.1 / peak
out = array.array("h")
for x in s:
    v = int((x - mean) * gain)
    out.extend((v, v))
with wave.open("/tmp/playback.wav", "wb") as w:
    w.setnchannels(2); w.setsampwidth(2); w.setframerate(48000)
    w.writeframes(out.tobytes())
E
uc _enadev Earpiece
sleep 4
amixer -c 0 cget name='Handset Volume' | tail -n 2
for _ in 1 2 3; do aplay -q -D hw:0,0 /tmp/playback.wav; sleep 1; done
uc _disdev Earpiece
rm -f /tmp/speech.wav /tmp/playback.wav
