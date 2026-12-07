#!/usr/bin/env python3
"""Block floating point sample codec for kit 016 (Groove Kit and Guitar).

Each run of 16 frames shares one shift (0..8) and every frame is a signed
8-bit mantissa, so a frame decodes as mantissa << shift on a 16-bit scale:
about 8.5 bits per frame, random access, one table read and one shift on the
device. Noise sits about 48 dB under the loudest frame of its 16-frame block,
so it follows the sound down into its tail.
MIT, copyright 2026 Open-XY contributors.
"""
import numpy as np

def require(condition, message):
    """Stays under python -O, unlike assert (tests/test_checks.py)."""
    if not condition:
        raise ValueError(message)


BLOCK = 16


def encode(x16):
    """x16: int array on a 16-bit scale, length a multiple of BLOCK."""
    x = np.asarray(x16, dtype=np.int64)
    require(len(x) % BLOCK == 0, 'kit016_bfp.py: check failed')
    mant = np.zeros(len(x), dtype=np.int8)
    shifts = np.zeros(len(x) // BLOCK, dtype=np.uint8)
    for b in range(len(shifts)):
        seg = x[b * BLOCK:(b + 1) * BLOCK]
        for s in range(9):
            q = np.round(seg / (1 << s)).astype(np.int64)
            if q.max() <= 127 and q.min() >= -128:
                break
        q = np.clip(np.round(seg / (1 << s)), -128, 127).astype(np.int64)
        mant[b * BLOCK:(b + 1) * BLOCK] = q
        shifts[b] = s
    return mant, shifts


def decode(mant, shifts):
    return mant.astype(np.int64) << np.repeat(shifts.astype(np.int64), BLOCK)


def cpp_arrays(ns_comment, mant, shifts):
    lines = ['static const signed char kMant[%d] = {' % len(mant)]
    for i in range(0, len(mant), 32):
        lines.append('    ' + ','.join(str(int(v)) for v in mant[i:i + 32]) + ',')
    lines += ['};', 'static const unsigned char kShift[%d] = {' % len(shifts)]
    for i in range(0, len(shifts), 48):
        lines.append('    ' + ','.join(str(int(v)) for v in shifts[i:i + 48]) + ',')
    lines.append('};')
    return lines
