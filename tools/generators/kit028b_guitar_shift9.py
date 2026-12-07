#!/usr/bin/env python3
"""Kit 028b: repack the guitar preview shift table (one 0..8 value per 16 frames)
five values per 16-bit word in base 9 (9^5 = 59049 fits) instead of two per byte.
Lossless; the device build still reads kShift. Rewrites machines/guitar/samples_pack.hpp."""
import re
from pathlib import Path
def require(condition, message):
    """Stays under python -O, unlike assert (tests/test_checks.py)."""
    if not condition:
        raise ValueError(message)


p = Path(__file__).resolve().parents[1] / 'machines/guitar/samples_pack.hpp'
s = p.read_text()
m = re.search(r'static const unsigned char kShift\[(\d+)\] = \{([^}]*)\};', s)
v = [int(x) for x in m.group(2).replace('\n', '').split(',') if x.strip()]
require(len(v) == int(m.group(1)) and all(0 <= x <= 8 for x in v), 'kit028b_guitar_shift9.py: check failed')
words = []
for i in range(0, len(v), 5):
    w = 0
    for k, x in enumerate(v[i:i + 5]):
        w += x * 9 ** k
    words.append(w)
body = ', '.join(map(str, words))
s = re.sub(r'static const unsigned char kShift4\[\d+\] = \{[^}]*\};\n',
           'static const unsigned short kShift9[%d] = {%s};\n' % (len(words), body), s)
s = s.replace('    if (opxy::preview_build) return (kShift4[block >> 1] >> ((block & 1u) << 2)) & 15u;\n',
              '    static const opxy::u32 kPow9[5] = {1, 9, 81, 729, 6561};\n'
              '    if (opxy::preview_build) return (opxy::u32(kShift9[block / 5u]) / kPow9[block % 5u]) % 9u;\n')
require('kShift4' not in s, 'kit028b_guitar_shift9.py: check failed')
p.write_text(s)
print('kShift', len(v), 'values ->', 2 * len(words), 'bytes')
