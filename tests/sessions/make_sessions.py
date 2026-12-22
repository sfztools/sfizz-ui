#!/usr/bin/env python3
"""Writes the VST3 and AU sessions, in every state version the plugins ever used.

The VST3 state is a sequence of little-endian fields, extended over time. See
SfizzVstState::load() for the reference. The AU state is a property list which
wraps the VST3 state.
"""
import plistlib
import struct
from pathlib import Path

HERE = Path(__file__).parent


def string(text):
    data = text.encode() + b"\0"
    return struct.pack("<i", len(data)) + data


def state(version):
    out = struct.pack("<Q", version)
    out += string("session.sfz")
    out += struct.pack("<fiii", -6.0, 32, 1, 16384)  # volume, voices, oversampling, preload
    if version >= 1:
        out += string("session.scl")
        out += struct.pack("<iff", 62, 442.0, 0.5)  # root key, frequency, stretch
    if version >= 3:
        out += struct.pack("<ii", 3, 2)  # sample quality, oscillator quality
    if version >= 5:
        out += struct.pack("<iih", 9, 1, 1)  # freewheeling qualities, sustain cancels release
    if version >= 4:
        out += struct.pack("<i", 25)  # last keyswitch
    if version >= 2:
        controllers = {7: 0.625, 10: 0.375, 20: 0.75, 21: 0.25, 300: 0.5}
        out += struct.pack("<I", len(controllers))
        for cc, value in controllers.items():
            out += struct.pack("<Hf", cc, value)
    return out


def four_cc(code):
    return int.from_bytes(code.encode(), "big")


for version in range(6):
    (HERE / "vst3" / f"version{version}.vststate").write_bytes(state(version))

with open(HERE / "au" / "session.aupreset", "wb") as f:
    plistlib.dump({
        "version": 0,
        "type": four_cc("aumu"),
        "subtype": four_cc("samp"),
        "manufacturer": four_cc("Sfzt"),
        "name": "session",
        "data": b"",
        "Processor State": state(5),
        "Controller State": b"",
    }, f)
