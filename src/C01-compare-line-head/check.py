"""Assertions behind claim C01, as ratios so they can be compared across machines."""

# (case, len, align, metric, op, limit); all rows use the 16 KB working set.
CHECKS = [
    ("equal", 16, "random", "time", ">=", 1.8),
    ("first", 16, "random", "time", ">=", 1.8),
    ("first", 16, "fixed56", "time", ">=", 2.0),
    ("equal", 16, "fixed56", "time", "<=", 1.6),
    ("equal", 64, "random", "time", "<=", 1.8),
    ("equal", 4096, "random", "time", "<=", 0.95),
    ("equal", 16, "random", "miss", ">=", 0.2),
    ("first", 16, "random", "miss", ">=", 0.1),
    ("first", 16, "fixed56", "miss", ">=", 0.2),
    ("equal", 16, "fixed56", "miss", "<=", 0.05),
    ("equal", 64, "random", "miss", "<=", 0.05),
    ("equal", "mixed", "random", "time", ">=", 1.1),
    ("mid", 128, "random", "time", "<=", 0.9),
]


def check(lines):
    """lines: one CPU's output. Returns [(name, value or None, ok or None)]."""
    rows = {}
    for f in (line.split() for line in lines):
        if len(f) == 8 and f[0] in ("first", "mid", "last", "equal"):
            rows[f[0], f[1], int(f[2]), f[3]] = f[4:]
    out = []
    for case, n, align, metric, op, limit in CHECKS:
        what = "linehead/plain time" if metric == "time" else "linehead branch misses"
        name = f"{case} {n} B {align}: {what} {op} {limit}"
        row = rows.get((case, str(n), 16, align))
        if row is None or (metric == "miss" and row[3] == "-"):
            out.append((name, None, None))
            continue
        value = float(row[1]) / float(row[0]) if metric == "time" else float(row[3])
        out.append((name, value, value >= limit if op == ">=" else value <= limit))
    return out
