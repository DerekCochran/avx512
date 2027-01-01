"""Assertions behind claim C11: rate ratios of mask layouts and of hoisted vs reloaded tables."""
from statistics import median

PEXT, COMPRESS, BYTES = range(3)
NAMES = ("pext", "compress", "bytes")

# (classes, rules, numerator, denominator, low, high) on GB/s, median over the four densities
# (they run the same instructions, so they act as repeats; one outlier must not decide).
MASKS = [
    *[(n, n // 2 if n != 19 else 9, BYTES, PEXT, 1.08, None) for n in (8, 12, 16, 19)],
    *[(n, n // 2 if n != 19 else 9, BYTES, COMPRESS, 1.1, None) for n in (8, 12, 16, 19)],
    (8, 4, PEXT, COMPRESS, 1.1, None),
    (12, 6, PEXT, COMPRESS, 1.1, None),
    (16, 8, PEXT, COMPRESS, 1.05, None),
    (19, 9, PEXT, COMPRESS, 0.92, 1.08),
    (8, 8, PEXT, COMPRESS, 1.08, None),
    (12, 12, PEXT, COMPRESS, 1.05, None),
    (16, 16, COMPRESS, PEXT, 1.08, None),
    (19, 19, COMPRESS, PEXT, 1.08, None),
    (8, 8, BYTES, PEXT, 1.08, None),
    (12, 12, BYTES, PEXT, 1.08, None),
    (19, 19, COMPRESS, BYTES, 1.08, None),
]

# (rows of 64 B, live vectors, low, high) on hoisted GB/s / reloaded GB/s.
LOOKUPS = [
    (8, 0, 1.1, None), (16, 0, 1.1, None), (32, 0, 1.1, None),
    (8, 16, 0.9, 1.1), (16, 16, 0.9, 1.1), (32, 16, 0.9, 1.1),
    (32, 24, None, 0.93), (32, 32, None, 0.93),
]

# (len, set_KB, low, high) on hoisted ns / reloaded ns, 2 KB table and 16 live vectors.
CALLS = [("1", "16", 1.25, None), ("64", "16", 1.25, None), ("4096", "16", 0.9, 1.12)]


def check(lines):
    """lines: one CPU's output. Returns [(name, value or None, ok or None)]."""
    masks, lookups, calls = {}, {}, {}
    for f in (line.split() for line in lines):
        if len(f) == 7 and f[0] == "masks":
            masks.setdefault((int(f[1]), int(f[2])), []).append([float(x) for x in f[4:]])
        elif len(f) == 5 and f[0] == "lookup":
            lookups[int(f[1]), int(f[2])] = float(f[3]) / float(f[4])
        elif len(f) == 5 and f[0] == "lsum":
            calls[f[1], f[2]] = float(f[3]) / float(f[4])

    def judge(name, value, low, high):
        if low is not None:
            name += f" >= {low}"
        if high is not None:
            name += f" <= {high}"
        ok = None
        if value is not None:
            ok = (low is None or value >= low) and (high is None or value <= high)
        return name, value, ok

    out = []
    for n, r, a, b, low, high in MASKS:
        rows = masks.get((n, r))
        value = None
        if rows:
            value = median(x[a] / x[b] for x in rows)
        out.append(judge(f"{n} classes {r} rules: {NAMES[a]}/{NAMES[b]} rate", value, low, high))
    for segs, live, low, high in LOOKUPS:
        out.append(judge(f"{segs * 64} B, {live} live: hoist/reload rate", lookups.get((segs, live)), low, high))
    for length, set_kb, low, high in CALLS:
        out.append(judge(f"{length} B calls: hoist/reload time", calls.get((length, set_kb)), low, high))
    return out
