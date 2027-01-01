"""Assertions behind claim C05: tail mask forms cost the same; chaining mask_cmpeq does not lose."""
from math import prod

NAMES = ("ind_and", "ind_each", "ind_chain", "ch_and", "ch_each", "ch_chain")
COUNTERS = ("ind3", "ch3", "ind3x4", "ch3x4", "ind4", "ch4", "ind4x4", "ch4x4")
TAIL_LENS = {"9", "15", "16", "17", "24", "32", "40", "63", "64", "65", "70"}  # starts < 64


def check(lines):
    """lines: one CPU's output. Returns [(name, value or None, ok or None)]."""
    times, counts, ports, control = {}, {}, {}, {}
    for f in (line.split() for line in lines):
        if len(f) == 5 + len(NAMES) and f[0] == "t" and f[3] == "0":
            times[f[1], f[2], int(f[4])] = dict(zip(NAMES, map(float, f[5:])))
        elif len(f) == 2 + len(COUNTERS) and f[0] == "count":
            counts[int(f[1])] = dict(zip(COUNTERS, map(float, f[2:])))
        elif len(f) == 3 and f[0] == "ports" and f[2] != "-":
            ports[f[1]] = float(f[2])
        elif f[:1] == ["control"]:
            control[f[1]] = int(f[2])

    def geomean(hit, lens, set_kb, variant, base):
        r = [v[variant] / v[base] for (h, n, s), v in times.items() if h == hit and n in lens and s == set_kb]
        return prod(r) ** (1 / len(r)) if r else None

    out = []

    def judge(name, value, low, high):
        out.append((name, value, None if value is None else low <= value <= high))

    for set_kb in (16, 512):
        for hit in ("absent", "late"):
            where = f"tail only, {hit}, {set_kb} KB"
            judge(f"{where}: each/AND time in 0.95..1.05",
                  geomean(hit, TAIL_LENS, set_kb, "ind_each", "ind_and"), 0.95, 1.05)
            judge(f"{where}: chained/AND time in 0.93..1.10",
                  geomean(hit, TAIL_LENS, set_kb, "ind_chain", "ind_and"), 0.93, 1.10)
    for hit, limit in (("absent", 0.97), ("late", 0.92)):
        judge(f"find loop 1-4 KB, {hit}, 16 KB: chained/independent time <= {limit}",
              geomean(hit, {"1024", "4096"}, 16, "ch_and", "ind_and"), 0, limit)
    for set_kb in (16, 512):
        row = counts.get(set_kb)
        judge(f"count {set_kb} KB: chained/independent rate, 3 compares >= 1.05",
              row and row["ch3"] / row["ind3"], 1.05, 9)
        judge(f"count {set_kb} KB: chained/independent rate, 4 compares >= 0.95",
              row and row["ch4"] / row["ind4"], 0.95, 9)
    judge("masked compare instructions/cycle, constant mask >= 1.8", ports.get("cmp_masked"), 1.8, 9)
    judge("masked compare instructions/cycle, chained <= 0.25", ports.get("cmp_chain"), 0, 0.25)
    for kind, wrong in (("all_nul", True), ("first_byte_not_nul", False)):
        got = control.get(kind)
        out.append((f"unmasked tail, {kind}: {'wrong' if wrong else 'still right'}", None,
                    None if got is None else (got > 0) == wrong))
    return out
