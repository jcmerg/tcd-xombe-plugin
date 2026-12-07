"""The encoder delay of the xombe plugin (plugin API 6, encode_delay), group xombe-delay.

xombe's encoder gives the frame of the audio 3 frames earlier for DMR, 4 for D-Star. tcd
holds the packets of such a stream until their frames come, drops the encoder's fillers
and drains it with silence after the last frame. An M17 stream into module A (Codec2 on
tcd's own vocoder, D-Star and DMR encoded from its audio by the plugin, overlay/base) must
therefore reach D-Star and DMR with every frame, the end not cut off, and the audio where
it is with an encoder without delay: not 60 or 80 ms late.

Results: /e2e/out/results/xombe-delay/<test>.json (+ .wav).
"""
import json
import os
import time

import numpy as np
import pytest

import audio
from clients.dmr import MMDVMClient
from clients.dstar import DExtraClient
from clients.m17 import M17Client

pytestmark = pytest.mark.needs_ambe

A = os.environ.get("URFD_A", "172.30.0.10")
RES = "/e2e/out/results/xombe-delay"


def reference():
    """3 s of speech, then 1 s of a 1 kHz tone up to the last sample: the tail is active"""
    speech = audio.load_fixture("en_male")[: 3 * audio.FS].astype(float)
    t = np.arange(audio.FS) / audio.FS
    tone = 6000 * np.sin(2 * np.pi * 1000 * t)
    return np.concatenate([speech, tone]).astype(np.int16)


def make(dst):
    if dst == "dmr":
        c = MMDVMClient(A, dmrid=1234004, callsign="DL1DDD", password="secret", module="A", tg=9001)
        assert c.login() == "ok"
        c.link(wait=0.05)
    else:
        c = DExtraClient(A, callsign="DL1AAA", module="A")
        c.connect()
    return c


@pytest.mark.parametrize("end", [True, False], ids=["end", "lost_end"])
@pytest.mark.parametrize("dst", ["dstar", "dmr"])
def test_m17_to(dst, end):
    """end False: the M17 stream's end frame is not sent, urfd ends the stream by its
    timeout; tcd sends the packets it holds 400 ms after the last frame, before that"""
    ref = reference()
    name = f"m17_to_{dst}" + ("" if end else "_lost_end")
    # the suite's callsigns: urfd sends a stream to DMR only for a callsign with a DMR id
    tx = M17Client(A, callsign="DL1HHH", module="A")
    tx.connect()
    rx = make(dst)
    try:
        time.sleep(1.0)
        rx.start_capture()
        tx.send_pcm(ref, end=end)
        rx.wait_quiet(1.0 if end else 2.5, timeout=15)
        cap = rx.stop_capture()
    finally:
        for c in (tx, rx):
            try:
                c.disconnect()
            except Exception:
                pass
        time.sleep(2.0)
    assert cap.streams, "nothing received"
    s = max(cap.streams, key=lambda s: len(s.frames))
    deg = cap.pcm()
    q = audio.quality(ref, deg, name)
    sent = len(ref) // 160
    # the tone's last 100 ms against the second before it: still there, not cut off
    tail = audio.dbfs(deg[-800:]) if len(deg) >= 800 else -120.0
    body = audio.dbfs(deg[-audio.FS:-800]) if len(deg) >= audio.FS else -120.0
    out = {"test": name, "sent_frames": sent, "received_frames": len(s.frames),
           "tail_dbfs": round(tail, 1), "tone_dbfs": round(body, 1), "quality": q, "streams": cap.summary()}
    os.makedirs(RES, exist_ok=True)
    with open(os.path.join(RES, name + ".json"), "w") as f:
        json.dump(out, f, indent=1, default=str)
    if len(deg):
        audio.save_wav(os.path.join(RES, name + ".wav"), deg)
    print(f"\n[{name}] {json.dumps(out, default=str)[:1500]}")
    assert q.get("ok") and q["coverage"] > 0.9, q
    # every frame of the transmission arrives: urfd passes on one or two frames fewer than
    # M17 sent with an encoder without delay as well (mbelib-neo); 3 or 4 short would be the delay
    assert sent - 2 <= len(s.frames) <= sent + 21, out
    # the end is not cut off: the tone runs to the last frame
    assert tail > body - 6, out
    # the audio lines up: an uncompensated delay would be 60 (DMR) or 80 ms (D-Star) late
    assert abs(q["delay_ms"]) < 40, out
