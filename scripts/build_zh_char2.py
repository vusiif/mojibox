"""Build resources/charlm/zh_char2.bin from libpinyin's interpolation2.text.

Usage: python -I scripts/build_zh_char2.py path/to/interpolation2.text [min_count]

The output is a compact cross-word character 2-gram PMI table used by lossy GBK
recovery (tools/encoding/mojibake/LossyGbkRecovery.cpp) to score word boundaries
when refining Partial (1-surviving-byte) characters with exact Viterbi decoding.

Each stored entry holds the u8-quantized pointwise mutual information bonus:
    pmi(a, b) = log(lambda * P_cross(b | a) + (1 - lambda) * P_char(b)) - log(P_char(b))
where P_cross(b | a) is estimated from cross-word transitions (last char of w1 ->
first char of w2) in libpinyin's 2-gram table, and P_char(b) from 1-gram character
counts. Pairs with count < min_count (default 50) fall back to log(1 - lambda).

Binary layout (little-endian):
  Header (28 bytes):
    b"LTC2", u32 version (1), u32 key_count (K), u32 entry_count (E),
    f32 qmin (-2.0), f32 qmax (8.0), f32 backoff (log(1 - lambda))
  Key table ((K + 1) * 6 bytes):
    K records of (u16 prev_char, u32 entry_offset), strictly sorted by prev_char,
    followed by 1 sentinel record (u16 0, u32 E).
  Entry table (E * 3 bytes):
    For each key k, entries [offset[k], offset[k + 1]) strictly sorted by u16 next_char,
    each packed as (u16 next_char, u8 quantized_pmi).
"""
import math
import struct
import sys
from collections import defaultdict

LAMBDA = 0.6
QMIN = -2.0
QMAX = 8.0


def is_gbk_bmp(ch: str) -> bool:
    if len(ch) != 1 or ord(ch) > 0xFFFF:
        return False
    try:
        ch.encode('gbk')
    except UnicodeEncodeError:
        return False
    return True


def quantize(val: float) -> int:
    q = int(round((val - QMIN) / (QMAX - QMIN) * 255.0))
    return max(0, min(255, q))


def main(src_path: str, out_path: str, min_count: int) -> None:
    char1: dict[str, int] = defaultdict(int)
    char2_cross: dict[str, dict[str, int]] = defaultdict(lambda: defaultdict(int))

    section = 0
    with open(src_path, encoding='utf-8') as f:
        for line in f:
            if line.startswith('\\1-gram'):
                section = 1
                continue
            if line.startswith('\\2-gram'):
                section = 2
                continue
            if line.startswith('\\end'):
                break
            if not line.startswith('\\item '):
                continue
            parts = line.split()
            if section == 1 and len(parts) >= 5:
                word = parts[2]
                cnt = int(parts[4])
                if cnt > 0:
                    for ch in word:
                        char1[ch] += cnt
            elif section == 2 and len(parts) >= 7:
                a = parts[2][-1]
                b = parts[4][0]
                cnt = int(parts[6])
                if cnt > 0:
                    char2_cross[a][b] += cnt

    total_c1 = sum(char1.values())
    assert total_c1 > 0, 'Empty 1-gram section'

    rows: list[tuple[int, list[tuple[int, int]]]] = []
    total_entries = 0
    for a in sorted(char2_cross, key=ord):
        if not is_gbk_bmp(a):
            continue
        row_counts = char2_cross[a]
        denom = sum(row_counts.values())
        if denom <= 0:
            continue
        entries: list[tuple[int, int]] = []
        for b in sorted(row_counts, key=ord):
            c12 = row_counts[b]
            if c12 < min_count or not is_gbk_bmp(b):
                continue
            p_b = (char1.get(b, 0) + 0.5) / (total_c1 + 5000.0)
            pmi = math.log(LAMBDA * (c12 / denom) + (1.0 - LAMBDA) * p_b) - math.log(p_b)
            entries.append((ord(b), quantize(pmi)))
        if entries:
            rows.append((ord(a), entries))
            total_entries += len(entries)

    backoff = math.log(1.0 - LAMBDA)
    key_count = len(rows)
    header = struct.pack('<4sIIIfff', b'LTC2', 1, key_count, total_entries, QMIN, QMAX, backoff)

    key_records = bytearray()
    entry_records = bytearray()
    offset = 0
    for a_code, entries in rows:
        key_records += struct.pack('<HI', a_code, offset)
        for b_code, qpmi in entries:
            entry_records += struct.pack('<HB', b_code, qpmi)
        offset += len(entries)
    key_records += struct.pack('<HI', 0, offset)
    assert offset == total_entries

    with open(out_path, 'wb') as out:
        out.write(header)
        out.write(key_records)
        out.write(entry_records)

    total_bytes = len(header) + len(key_records) + len(entry_records)
    print(f'{key_count} keys, {total_entries} entries, {total_bytes} bytes ({total_bytes / 1024:.1f} KiB) -> {out_path}')


if __name__ == '__main__':
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    main(sys.argv[1], 'resources/charlm/zh_char2.bin', int(sys.argv[2]) if len(sys.argv) == 3 else 50)
