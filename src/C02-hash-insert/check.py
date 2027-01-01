"""Assertions behind claim C02, as ratios or branch misses per key so they compare across machines."""

NAMES = ("scalar", "vhash", "ld_st", "ga_st", "ld_sc", "ga_sc", "retry", "nocf")

# (stream, load, set_KB, variant, baseline, metric, op, limit); all rows use 4096-key calls.
CHECKS = [
    ("new", "1/4", 16, "ga_sc", "scalar", "time", ">=", 1.15),
    ("new", "1/4", 512, "ga_sc", "scalar", "time", ">=", 1.1),
    ("new", "3/4", 16, "ga_sc", "scalar", "time", "<=", 1.0),
    ("half", "1/4", 16, "ga_sc", "scalar", "time", "<=", 0.7),
    ("hot", "1/4", 512, "ga_sc", "scalar", "time", ">=", 1.35),
    ("spread", "1/4", 16, "ga_sc", "scalar", "time", ">=", 1.6),
    ("spread", "1/4", 16, "ga_sc", "ld_sc", "time", ">=", 1.5),
    ("hot", "1/4", 512, "ga_sc", "ld_sc", "time", ">=", 1.5),
    ("spread", "1/4", 16, "ga_sc", "nocf", "time", "<=", 1.15),
    ("spread", "1/4", 16, "ld_sc", "ld_st", "time", "<=", 0.7),
    ("new", "1/4", 16, "retry", "ga_sc", "time", ">=", 1.2),
    ("new", "1/4", 16, "ga_sc", "scalar", "miss", "<=", 0.9),
    ("half", "1/4", 16, "ga_sc", "scalar", "miss", "<=", 0.5),
]


def check(lines):
    """lines: one CPU's output. Returns [(name, value or None, ok or None)]."""
    rows = {}
    for f in (line.split() for line in lines):
        if len(f) == 4 + 2 * len(NAMES) and f[2] == "4096":
            rows[f[0], f[1], int(f[3])] = (dict(zip(NAMES, f[4:])), dict(zip(NAMES, f[4 + len(NAMES):])))
    out = []
    for stream, load, kb, variant, base, metric, op, limit in CHECKS:
        name = f"{stream} {load} {kb} KB: {variant}/{base} {metric} {op} {limit}"
        row = rows.get((stream, load, kb))
        values = row and row[metric == "miss"]
        if not values or "-" in (values[variant], values[base]):
            out.append((name, None, None))
            continue
        value = float(values[variant]) / float(values[base])
        out.append((name, value, value >= limit if op == ">=" else value <= limit))
    return out
