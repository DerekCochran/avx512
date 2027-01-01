"""Assertions behind claim C08: core cycles and memory operations per 64 B block."""

MODES = ("inl", "call", "abi", "ptr")

# (config (K, S, W), variant, baseline variant, op, limit) on cycles per block, 16 KB, offset 0.
CYCLES = [
    ((4, 0, 1), "call", "inl", ">=", 1.2),
    ((4, 0, 32), "call", "inl", "<=", 1.12),
    ((4, 0, 1), "abi", "call", "<=", 1.05),
    ((16, 0, 1), "abi", "call", "<=", 1.15),
    ((1, 4, 1), "abi", "call", ">=", 1.7),
    ((4, 4, 1), "abi", "call", ">=", 1.3),
    ((4, 8, 1), "abi", "call", ">=", 1.3),
    ((4, 4, 32), "abi", "call", "<=", 1.1),
    ((4, 4, 1), "ptr", "abi", "<=", 1.1),
    ((4, 4, 1), "ptr", "abi", ">=", 0.9),
]

# (config, variant, event, op, limit) on events per block.
COUNTS = [
    ((4, 8, 1), "inl", "stores", "<=", 0.2),
    ((4, 8, 1), "call", "stores", "<=", 1.2),
    ((4, 4, 1), "abi", "stores", ">=", 4.8),
    ((4, 8, 1), "abi", "stores", ">=", 8.8),
    ((4, 8, 1), "ptr", "stores", ">=", 8.8),
    ((4, 8, 1), "abi", "stlf", ">=", 8.5),
]


def check(lines):
    """lines: one CPU's output. Returns [(name, value or None, ok or None)]."""
    cycles, counts, sums = {}, {}, {}
    for f in (line.split() for line in lines):
        if len(f) == 13 and f[0] == "peak" and f[4] == "0":
            cycles[tuple(map(int, f[1:4]))] = dict(zip(MODES, map(float, f[5:9])))
        elif len(f) == 10 and f[0] == "count" and f[7] != "-":
            counts[tuple(map(int, f[1:4])), f[4]] = {"stores": float(f[8]), "stlf": float(f[9])}
        elif len(f) == 11 and f[0] == "sum":
            sums[tuple(map(int, f[1:4])), f[4], f[5], f[6]] = dict(zip(MODES, map(float, f[7:])))

    def judge(name, value, op, limit):
        ok = None if value is None else value >= limit if op == ">=" else value <= limit
        return name, value, ok

    out = []
    for cfg, variant, base, op, limit in CYCLES:
        row = cycles.get(cfg)
        value = row[variant] / row[base] if row and row[base] else None
        out.append(judge("K%d S%d W%d: %s/%s cycles %s %s" % (*cfg, variant, base, op, limit), value, op, limit))
    for cfg, variant, event, op, limit in COUNTS:
        value = counts.get((cfg, variant), {}).get(event)
        out.append(judge("K%d S%d W%d: %s %s/block %s %s" % (*cfg, variant, event, op, limit), value, op, limit))
    row = sums.get(((4, 0, 1), "4096", "0", "16"))
    out.append(judge("K4 S0 W1, 4 KB calls: call/inl time >= 1.15", row and row["call"] / row["inl"], ">=", 1.15))
    return out
