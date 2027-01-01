"""Assertions behind claim C12: time ratios between the loaders, and fallback mispredictions."""

NAMES = ("xmm", "xmmu", "w64", "w64c", "w64s", "w128", "w64nb", "w64cnb")
N = len(NAMES)

L1 = ("16", "shuf")
# (dist, set_KB, order, variant, baseline, op, limit) on ns per 4 keys.
CHECKS = []
for d in ("fix8", "fix16", "u1-16"):
    CHECKS += [(d, *L1, "w64cnb", "xmm", "<=", 0.75),
               (d, *L1, "w64nb", "xmm", "<=", 0.8),
               (d, *L1, "w64c", "xmm", "<=", 0.85),
               (d, *L1, "w64", "w64nb", ">=", 1.15),
               (d, *L1, "w128", "xmm", ">=", 1.03)]
for kb in ("65536", "262144"):
    CHECKS += [("u1-16", kb, "seq", "w64cnb", "w64nb", "<=", 0.7),
               ("u1-16", kb, "seq", "w64c", "w64", "<=", 0.7)]
# Keys that do not always fit.
CHECKS += [("rare16", *L1, "w64", "xmm", ">=", 1.3),
           ("rare4", *L1, "w64", "xmm", ">=", 2.0),
           ("u1-32", *L1, "w64", "xmm", ">=", 2.0),
           ("u40-64", *L1, "w64", "xmm", ">=", 1.1),
           ("u1-32", *L1, "w128", "xmm", ">=", 1.03),
           ("rare4", *L1, "w128", "xmm", ">=", 1.2),
           ("u1-64", *L1, "w128", "xmm", ">=", 1.8)]

# (dist, variant, op, limit) on ns per call with the tape ending at an unmapped page / mid-page.
TAIL = [("fix8", "xmm", ">=", 5), ("fix8", "w64", ">=", 5), ("fix8", "w128", ">=", 10),
        ("fix8", "w64c", "<=", 1.3), ("fix8", "w64cnb", "<=", 1.3), ("fix8", "xmmu", "<=", 1.3)]


def check(lines):
    """lines: one CPU's output. Returns [(name, value or None, ok or None)]."""
    times, misses, tails = {}, {}, {}
    for f in (line.split() for line in lines):
        if len(f) == 6 + 2 * N and f[0] == "load":
            key = f[1], f[2], f[3]
            times[key] = {n: float(x) for n, x in zip(NAMES, f[6:6 + N]) if x != "-"}
            misses[key] = {n: float(x) for n, x in zip(NAMES, f[6 + N:]) if x != "-"}
        elif len(f) == 3 + N and f[0] == "tail":
            tails[f[1], f[2]] = dict(zip(NAMES, map(float, f[3:])))

    def judge(name, value, op, limit):
        ok = None if value is None else value >= limit if op == ">=" else value <= limit
        return name, value, ok

    out = []
    for d, kb, order, variant, base, op, limit in CHECKS:
        row = times.get((d, kb, order))
        value = row[variant] / row[base] if row else None
        out.append(judge(f"{d} {kb} KB {order}: {variant}/{base} time {op} {limit}", value, op, limit))
    for d, variant, op, limit in (("rare16", "w64", ">=", 0.1), ("rare4", "w64", ">=", 0.35),
                                  ("rare4", "xmm", "<=", 0.05)):
        value = misses.get((d, *L1), {}).get(variant)
        out.append(judge(f"{d} 16 KB shuf: {variant} branch misses/4 keys {op} {limit}", value, op, limit))
    for d, variant, op, limit in TAIL:
        guard, mid = tails.get((d, "guard")), tails.get((d, "mid"))
        value = guard[variant] / mid[variant] if guard and mid else None
        out.append(judge(f"tail {d}: {variant} guard/mid time {op} {limit}", value, op, limit))
    return out
