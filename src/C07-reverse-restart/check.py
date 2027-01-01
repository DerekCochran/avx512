"""Assertions behind claim C07: reverse search speed and the cost of restarting a find-first call."""
import math

FIND = ("fwd1", "rev1", "fwd4", "rev4", "fwd4al", "rev4al")
PEAK = FIND + ("rev4pf",)
ALL = ("fwd_drain", "rev_bzhi", "rev_xor", "rev_restart", "rev_flip")
SET = ("nib_rebuild", "nib_prepared", "bm_rebuild", "bm_prepared", "list_rebuild", "bm_inline", "drain_nib", "drain_bm")


def gmean(values):
    values = list(values)
    return math.exp(sum(map(math.log, values)) / len(values)) if values else None


def check(lines):
    """lines: one CPU's output. Returns [(name, value or None, ok or None)]."""
    peak, find, alls, sets = {}, {}, {}, {}
    for f in (line.split() for line in lines):
        if f[:1] == ["peak"] and len(f) == 3 + len(PEAK) and f[1].isdigit():
            peak[int(f[1]), int(f[2])] = dict(zip(PEAK, map(float, f[3:])))
        elif f[:1] == ["find"] and len(f) == 5 + len(FIND) and f[2].isdigit():
            find[f[1], int(f[2]), f[3], int(f[4])] = dict(zip(FIND, map(float, f[5:])))
        elif f[:1] == ["all"] and len(f) == 3 + len(ALL) and f[1].isdigit():
            alls[int(f[1]), int(f[2])] = dict(zip(ALL, map(float, f[3:])))
        elif f[:1] == ["set"] and len(f) == 5 + len(SET) and f[1].isdigit():
            sets[int(f[1]), int(f[2]), int(f[3]), int(f[4])] = dict(zip(SET, map(float, f[5:])))

    out = []

    def judge(name, values, lo=None, hi=None):
        v = gmean(values)
        ok = None if v is None else (lo is None or v >= lo) and (hi is None or v <= hi)
        out.append((name, v, ok))

    def ratio(rows, keep, a, b):
        return [r[a] / r[b] for k, r in rows.items() if keep(k)]

    # Reverse scans as fast as forward ones (geometric means over rows).
    judge("full scan <= 512 KB: rev4/fwd4 rate 0.85-1.15", ratio(peak, lambda k: k[0] <= 512, "rev4", "fwd4"), 0.85, 1.15)
    judge("full scan >= 16 MB: rev4/fwd4 rate 0.9-1.1", ratio(peak, lambda k: k[0] >= 16384, "rev4", "fwd4"), 0.9, 1.1)
    # Noisy in DRAM (0.83-1.03 between runs), so this only rules out a useful gain.
    judge("full scan 256 MB: software prefetch/none rate <= 1.05", ratio(peak, lambda k: k[0] == 262144, "rev4pf", "rev4"), hi=1.05)
    judge("full scan 16 KB: 1x/4x unrolled rate <= 0.75", ratio(peak, lambda k: k[0] == 16, "rev1", "rev4"), hi=0.75)
    judge("find-first, all rows: rev1/fwd1 time 0.9-1.2", ratio(find, lambda k: True, "rev1", "fwd1"), 0.9, 1.2)
    # Draining from the top of the mask.
    l1 = lambda k: k[1] == 16 and k[0] <= 5
    judge("L1 dense find-all: lzcnt+bzhi/forward blsr time >= 1.2", ratio(alls, l1, "rev_bzhi", "fwd_drain"), lo=1.2)
    judge("L1 dense find-all: lzcnt+xor/lzcnt+bzhi time >= 1.1", ratio(alls, l1, "rev_xor", "rev_bzhi"), lo=1.1)
    judge("L1 dense find-all: flipped vector/forward time <= 1.15", ratio(alls, l1, "rev_flip", "fwd_drain"), hi=1.15)
    judge("L1 dense find-all: restarted rfind/lzcnt drain time >= 4", ratio(alls, l1, "rev_restart", "rev_bzhi"), lo=4)
    # Restart and setup cost.
    dense = lambda k: k[0] in (1, 5, 16) and k[3] == 16
    judge("L1 byte set, hit per 1-16 B: inline restart/drain time >= 5", ratio(sets, dense, "bm_inline", "drain_bm"), lo=5)
    judge("L1 per hit: bitmap rebuilt/prepared time <= 1.08", ratio(sets, dense, "bm_rebuild", "bm_prepared"), hi=1.08)
    judge("L1 per hit: two-compress filter rebuilt/prepared time <= 1.08", ratio(sets, dense, "nib_rebuild", "nib_prepared"), hi=1.08)
    judge("L1 per hit: byte list rebuilt/prepared time >= 1.4", ratio(sets, dense, "list_rebuild", "bm_prepared"), lo=1.4)
    short = lambda k: k[0] == 0 and k[1] in (1, 8, 16) and k[3] == 16
    judge("L1 short strings: byte list rebuilt/prepared time >= 2.5", ratio(sets, short, "list_rebuild", "bm_prepared"), lo=2.5)
    judge("L1 short strings: two-compress rebuilt/prepared time <= 1.2", ratio(sets, short, "nib_rebuild", "nib_prepared"), hi=1.2)
    return out
