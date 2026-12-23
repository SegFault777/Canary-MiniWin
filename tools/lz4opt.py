#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""An LZ4 *block* compressor with an optimal parse (1.1-alpha-15-aa), for the kernel image: tools/pack_kernel.py.

The greedy compressor of tools/gen_hangul_font.py takes the longest match at each position. Here the longest match is found at EVERY position first, and then the parse with
the fewest output bytes is chosen from the end of the file backwards: a literal costs a byte (plus one for every 255 of a long run), a match costs a token and two offset bytes
(plus its length extension). The output is the same plain block format, so src/arch/i386/boot/stage2.asm reads it unchanged."""
import struct

MINMATCH, WINDOW = 4, 65535
LONG = 192                      # a match this long is taken whole, and the positions inside it inherit it instead of being searched again

def find_matches(data, chain):
    n = len(data)
    lens, offs = [0] * n, [0] * n
    heads, prev = {}, [-1] * n
    i = 0
    while i < n:
        key = data[i:i + 4]
        if i <= n - 12:                                  # the format: no match starts in the last 12 bytes
            max_len = n - 5 - i                          # ... and none reaches into the last 5
            if i and lens[i - 1] > LONG:
                lens[i], offs[i] = lens[i - 1] - 1, offs[i - 1]
            else:
                cand, tries, best, off = heads.get(key, -1), chain, 3, 0
                while cand >= 0 and tries and i - cand <= WINDOW:
                    if best < max_len and data[cand + best] == data[i + best]:       # can this one be longer at all?
                        k = 0
                        while k + 32 <= max_len and data[cand + k:cand + k + 32] == data[i + k:i + k + 32]:
                            k += 32
                        while k < max_len and data[cand + k] == data[i + k]:
                            k += 1
                        if k > best:
                            best, off = k, i - cand
                    cand, tries = prev[cand], tries - 1
                if best >= MINMATCH and off:
                    lens[i], offs[i] = best, off
        if len(key) == 4:
            prev[i] = heads.get(key, -1)
            heads[key] = i
        i += 1
    return lens, offs

def ext(v):
    """Extension bytes a 4-bit length field of value v needs."""
    return 0 if v < 15 else (v - 15) // 255 + 1

def compress(data, chain=96):
    n = len(data)
    lens, offs = find_matches(data, chain)
    cost = [0] * (n + 1)                                 # bytes needed from i to the end
    run = [0] * (n + 1)                                  # literals that the best parse from i begins with (to price the run's length bytes)
    take = [0] * (n + 1)                                 # match length chosen at i; 0 = literal
    for i in range(n - 1, -1, -1):
        r = run[i + 1] + 1
        best = cost[i + 1] + 1 + ext(r) - ext(r - 1)
        choice = 0
        m = lens[i]
        if m >= MINMATCH:
            for length in (range(MINMATCH, m + 1) if m <= LONG else (m,)):
                c = 3 + ext(length - MINMATCH) + cost[i + length]
                if c <= best:                            # on a tie the match: fewer literal bytes, fewer sequences later
                    best, choice = c, length
        cost[i], take[i], run[i] = best, choice, 0 if choice else r
    out = bytearray()
    def emit(start, end, offset, mlen):
        lit = end - start
        out.append((min(lit, 15) << 4) | (min(mlen - MINMATCH, 15) if mlen else 0))
        def more(v):
            while v >= 255:
                out.append(255); v -= 255
            out.append(v)
        if lit >= 15: more(lit - 15)
        out.extend(data[start:end])
        if mlen:
            out.extend(struct.pack("<H", offset))
            if mlen - MINMATCH >= 15: more(mlen - MINMATCH - 15)
    i = anchor = 0
    while i < n:
        if take[i]:
            emit(anchor, i, offs[i], take[i])
            i += take[i]
            anchor = i
        else:
            i += 1
    emit(anchor, n, 0, 0)
    return bytes(out)
