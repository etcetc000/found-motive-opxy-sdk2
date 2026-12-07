#!/usr/bin/env python3
"""Bakes machines/guitar/samples.hpp and machines/guitar/chords.hpp for kit 016.

Samples: Martin HD28 Vintage steel-string acoustic, one plucked note every
three semitones from E2 to B5, recorded by Jeff Learman for the Discord SFZ GM
Bank (CC0, see /path/to/samples016/hd28/LICENSE-CC0.txt). Per note:
the pitch is measured as the median of harmonics 2 to 5 (the low strings' fundamentals are weak in the recordings) (the recordings sit 8 to
15 cents flat) and corrected in the step table so every string lands in tune;
the level is matched; the note is cut to a strum-length ring with a gentle
fade. Each note is stored twice in 8-bit block floating point
(tools/kit016_bfp.py): the first 64 ms at 32 kHz (the pick attack keeps its
air) and the whole note at 24 kHz (nothing above 11 kHz survives the first
50 ms, measured 55 to 65 dB down), the engine switches over at 64 ms.
Chords: real guitar shapes (open chords and barres), and their 7th, add9 and
sus colors chosen by a voice-leading score that avoids muddy close intervals
low down. Run from the repository root: python tools/kit016_guitar.py
MIT (this script), copyright 2026 Open-XY contributors.
"""
import sys, json
from pathlib import Path
import numpy as np
import soundfile as sf
from scipy.signal import resample_poly
def require(condition, message):
    """Stays under python -O, unlike assert (tests/test_checks.py)."""
    if not condition:
        raise ValueError(message)


sys.path.insert(0, str(Path(__file__).resolve().parent))
import kit016_bfp as bfp

ROOT = Path(__file__).resolve().parent.parent
SRC = Path('/path/to/samples016/hd28')
OUT = ROOT / 'machines/guitar'
NOTES = [40, 43, 46, 49, 52, 55, 58, 61, 64, 68, 71, 74, 77, 80, 83]
HEAD = 2048           # frames at 32 kHz (64 ms)
GUARD = 32


def cents_of(x, r, midi):
    f0 = 440 * 2 ** ((midi - 69) / 12)
    seg = x[int(0.15 * r):int(1.0 * r)]
    n = 1 << 20
    X = np.abs(np.fft.rfft(seg * np.hanning(len(seg)), n))
    fr = np.fft.rfftfreq(n, 1 / r)
    est, w = [], []
    for k in (2, 3, 4, 5):
        lo, hi = np.searchsorted(fr, [k * f0 * 0.97, k * f0 * 1.03])
        i = lo + np.argmax(X[lo:hi])
        a, b, c = np.log(X[i - 1:i + 2] + 1e-12)
        p = 0.5 * (a - c) / (a - 2 * b + c)
        est.append((fr[i] + p * (fr[1] - fr[0])) / k)
        w.append(X[i])
    f = float(np.median(est))
    return 1200 * np.log2(f / f0), [1200 * np.log2(e / f0) for e in est]


def ring_seconds(midi):
    return 2.2 if midi <= 52 else 1.8 if midi <= 64 else 1.3


def load():
    out = []
    for m in NOTES:
        f = next(SRC.glob('MartinGM2_%03d_*.wav' % m))
        x, r = sf.read(f)
        if x.ndim > 1:
            x = x.mean(axis=1)
        require(r == 44100, 'kit016_guitar.py: check failed')
        c, parts = cents_of(x, r, m)
        n = min(len(x), int(ring_seconds(m) * r))
        x = x[:n].copy()
        # Fade the last 35 percent (raised cosine) so the cut sounds like a damped string.
        fl = int(n * 0.35)
        x[n - fl:] *= 0.5 + 0.5 * np.cos(np.linspace(0, np.pi, fl))
        # Level: match RMS over the first 300 ms, highs a touch lower.
        rms = np.sqrt(np.mean(x[:int(0.3 * r)] ** 2))
        x *= (0.16 * 10 ** (-(m - 40) / 43 * 1.5 / 20)) / rms
        out.append(dict(midi=m, file=f.name, cents=float(c), parts=parts, x=x, seconds=n / r))
    peak = max(np.max(np.abs(o['x'])) for o in out)
    for o in out:
        o['x'] *= 0.94 / peak
    return out


def pad16(a):
    a = np.concatenate([a, np.zeros(GUARD)])
    return np.concatenate([a, np.zeros((-len(a)) % bfp.BLOCK)])


# ---- chords ----
OPEN = [40, 45, 50, 55, 59, 64]
MAJ = {0: 'x32010', 1: 'x43121', 2: 'xx0232', 3: 'x65343', 4: '022100', 5: '133211',
       6: '244322', 7: '320003', 8: '466544', 9: 'x02220', 10: 'x13331', 11: 'x24442'}
MIN = {0: 'x35543', 1: 'x46654', 2: 'xx0231', 3: 'x68876', 4: '022000', 5: '133111',
       6: '244222', 7: '355333', 8: '466444', 9: 'x02210', 10: 'x13321', 11: 'x24432'}


def shape(s):
    # Shapes use frets up to 8; written as digits.
    return [None if ch == 'x' else OPEN[i] + int(ch) for i, ch in enumerate(s)]


def dim_voicing(root):
    b = 40 + (root - 40) % 12
    if b < 45:
        b += 12 if b < 43 else 0
    # e.g. B dim x2343x: root, b5, root, b3 on A/D/G/B strings.
    return [None, b, b + 6, b + 12, b + 15, None] if b >= 45 else [b, None, b + 6, b + 12, b + 15, None]


def mud(v):
    notes = sorted(n for n in v if n is not None)
    pen = 0.0
    for a, b in zip(notes, notes[1:]):
        d = b - a
        if d <= 2:
            pen += 6 if a < 60 else 3 if d == 1 else 1
        if d <= 4 and a < 50:
            pen += 4
    return pen


def color(base, root, add, drop):
    """Replace one doubled tone (not the bass) with `add` (pitch class offset from root)."""
    bass = next(i for i, n in enumerate(base) if n is not None)
    pcs = [(n - root) % 12 if n is not None else None for n in base]
    best = None
    for i, n in enumerate(base):
        if n is None or i == bass:
            continue
        pc = pcs[i]
        if pcs.count(pc) < 2 and pc not in drop:
            continue
        for d in range(-3, 4):
            if (pc + d - add) % 12 == 0:
                v = list(base)
                v[i] = n + d
                if v[i] < OPEN[i]:
                    continue
                need = [p for p in set(pcs) if p is not None and p not in drop]
                have = [(m - root) % 12 for m in v if m is not None]
                if any(p not in have for p in need if p != pc) or (pc not in have and pc not in drop):
                    continue
                score = mud(v) + abs(d) * 0.3 - i * 0.2
                if best is None or score < best[0]:
                    best = (score, v)
    return best[1] if best else base


def voicing(root, q):
    if q in ('M', 'M7', '7', 'add9', 'sus4', 'sus2'):
        base = shape(MAJ[root])
    elif q in ('m', 'm7', 'madd9'):
        base = shape(MIN[root])
    else:
        base = dim_voicing(root)
    if q == 'M7':
        return color(base, root, 11, ())
    if q == '7':
        return color(base, root, 10, ())
    if q == 'm7':
        return color(base, root, 10, ())
    if q in ('add9', 'madd9'):
        v = color(base, root, 2, ())
        # Too close low down (a 9th rubbing on the 3rd under middle C): use the 7th instead.
        if mud(v) > mud(base) + 2:
            return voicing(root, 'm7' if q == 'madd9' else 'M')
        return v
    if q in ('sus4', 'sus2'):
        # Every third moves: up a semitone to the 4th, or down a tone to the 2nd.
        return [n if n is None or (n - root) % 12 != 4 else n + (1 if q == 'sus4' else -2) for n in base]
    if q == 'm7b5':
        return color(base, root, 10, ())
    return base


# Mode table: degree qualities per mode. Modes: major, minor, major 7, minor 7, major add9, minor add9.
MODES = [
    ([0, 2, 4, 5, 7, 9, 11], ['M', 'm', 'm', 'M', 'M', 'm', 'dim']),
    ([0, 2, 3, 5, 7, 8, 10], ['m', 'dim', 'M', 'm', 'm', 'M', 'M']),
    ([0, 2, 4, 5, 7, 9, 11], ['M7', 'm7', 'm7', 'M7', '7', 'm7', 'm7b5']),
    ([0, 2, 3, 5, 7, 8, 10], ['m7', 'm7b5', 'M7', 'm7', 'm7', 'M7', '7']),
    ([0, 2, 4, 5, 7, 9, 11], ['add9', 'm7', 'm', 'add9', 'sus4', 'madd9', 'm7b5']),
    ([0, 2, 3, 5, 7, 8, 10], ['madd9', 'm7b5', 'add9', 'madd9', 'm7', 'add9', 'add9']),
]
# Non-scale keys (semitone above the key): borrowed chords.
BORROW_MAJ = {1: (1, 'M'), 3: (3, 'M'), 6: (5, 'M'), 8: (8, 'M'), 10: (10, 'M')}
BORROW_MIN = {1: (1, 'M'), 4: (3, 'M'), 6: (5, 'm'), 9: (5, 'M'), 11: (7, 'M')}


def chord_for(mode, rel):
    degs, quals = MODES[mode]
    if rel in degs:
        i = degs.index(rel)
        return rel, quals[i]
    off, q = (BORROW_MAJ if mode % 2 == 0 else BORROW_MIN)[rel]
    if mode >= 2 and q == 'M':
        q = 'M7' if mode < 4 else 'add9'
    return off, q


def main():
    notes = load()
    mant_all, shift_all, table, report = [], [], [], []
    at = 0
    for o in notes:
        x = o['x']
        h = resample_poly(x, 320, 441)[:HEAD]
        h = pad16(np.concatenate([h, resample_poly(x, 320, 441)[HEAD:HEAD + 64]]))
        b = pad16(resample_poly(x, 80, 147))
        segs = []
        for s in (h, b):
            q = np.clip(np.round(s * 32767), -32768, 32767).astype(np.int64)
            m, sh = bfp.encode(q)
            mant_all.append(m); shift_all.append(sh)
            segs.append((at, len(s)))
            at += len(s)
        bl = int(round(len(x) * 24000 / 44100))
        table.append((segs[0][0], segs[1][0], bl, o['midi'], o['cents']))
        report.append(dict(midi=o['midi'], file=o['file'], cents=round(o['cents'], 2),
                           harmonic_cents=[round(c, 2) for c in o['parts']], seconds=round(o['seconds'], 3)))
    mant = np.concatenate(mant_all); shifts = np.concatenate(shift_all)
    L = ['// Generated by tools/kit016_guitar.py from the Martin HD28 Vintage samples by',
         '// Jeff Learman (Discord SFZ GM Bank, CC0 1.0). Do not edit.',
         '#pragma once', '#include <opxy/types.hpp>', '', 'namespace guitar {',
         '// One recorded note: the 32 kHz head (64 ms) and the whole note at 24 kHz.',
         'struct Note { opxy::u32 head, body, body_length; };',
         'static const opxy::u32 kHeadFrames = %d;' % HEAD,
         'static const Note kNotes[%d] = {' % len(table)]
    for hd, bd, bl, m, c in table:
        L.append('    {%d, %d, %d},  // MIDI %d, measured %+.1f cents' % (hd, bd, bl, m, c))
    L.append('};')
    # Per MIDI note 28..99: which recording and the 32 kHz step in Q16 with the tuning correction.
    picks, steps = [], []
    for n in range(28, 100):
        i = int(np.argmin([abs(n - m) + (0.1 if m < n else 0) for m in NOTES]))
        c = table[i][4]
        st = 2 ** ((n - NOTES[i] - c / 100) / 12) * 32000 / 44100 * 65536
        picks.append(i); steps.append(int(round(st)))
    L.append('// MIDI 28..99: recording index and 32 kHz step (Q16), corrected by the measured cents.')
    L.append('static const unsigned char kPick[72] = {' + ','.join(map(str, picks)) + '};')
    L.append('static const opxy::u32 kStep[72] = {' + ','.join(map(str, steps)) + '};')
    L += bfp.cpp_arrays('', mant, shifts)
    L.append('}')
    (OUT / 'samples.hpp').write_text('\n'.join(L) + '\n')
    # Chords: [mode][key 0..11 relative][6 strings], 0 = string not played.
    C = ['// Generated by tools/kit016_guitar.py. Real guitar voicings (low E to high e) per',
         '// mode and key, MIDI notes, 0 = string not played. MIT, copyright 2026 Open-XY contributors.',
         '#pragma once', '', 'namespace guitar {',
         'static const unsigned char kChords[6][12][12][6] = {']
    names = []
    for mode in range(6):
        C.append('  {')
        for key in range(12):
            row = []
            for rel in range(12):
                off, q = chord_for(mode, rel)
                v = voicing((key + off) % 12, q)
                row.append('{' + ','.join(str(n or 0) for n in v) + '}')
                if key == 0:
                    names.append((mode, rel, (key + off) % 12, q, v))
            C.append('    {' + ','.join(row) + '},')
        C.append('  },')
    C += ['};', '}']
    (OUT / 'chords.hpp').write_text('\n'.join(C) + '\n')
    rep = dict(notes=report, pcm_bytes=int(len(mant) + len(shifts)), frames=int(len(mant)),
               c_chords=[dict(mode=m, key=r, root=ro, quality=q, notes=[n for n in v]) for m, r, ro, q, v in names])
    (ROOT / 'local/kit016_guitar_report.json').write_text(json.dumps(rep, indent=1))
    print('bytes', len(mant) + len(shifts))
    for r in report:
        print(r['midi'], r['cents'], r['harmonic_cents'], r['seconds'])


if __name__ == '__main__':
    main()
