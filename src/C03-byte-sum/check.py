"""Assertions behind claim C03: peak-rate and time ratios, port throughput and overflow."""

NAMES = ("sad1", "sad4", "sad8", "dp1", "dp4", "dp8", "alt4", "alt8")

# (row, variant, baseline row, baseline, op, limit). A row is (kind, len, align, set_KB);
# peak rows hold GB/s (higher is faster), sum rows ns/call (lower is faster).
PEAK = ("peak", "16384", 0, "-")
SPLIT = ("peak", "16384", 1, "-")
CHECKS = [
    (PEAK, "sad1", PEAK, "sad4", "<=", 0.7),
    (PEAK, "sad8", PEAK, "sad4", "<=", 1.2),
    (PEAK, "alt4", PEAK, "sad4", "<=", 1.1),
    (PEAK, "alt8", PEAK, "sad8", "<=", 1.15),
    (PEAK, "dp4", PEAK, "sad4", "<=", 1.0),
    (SPLIT, "sad4", PEAK, "sad4", "<=", 0.85),
    (SPLIT, "alt4", SPLIT, "sad4", "<=", 1.1),
    (("sum", "4096", 0, "16"), "sad1", ("sum", "4096", 0, "16"), "sad4", ">=", 1.3),
    (("sum", "65536", 0, "512"), "alt4", ("sum", "65536", 0, "512"), "sad4", ">=", 0.9),
]

# (loop, baseline loop, op, limit) on instructions/cycle.
PORTS = [
    ("sad_c1", None, "<=", 0.4),
    ("dp_c1", None, "<=", 0.3),
    ("sad_c8", None, ">=", 1.8),
    ("mix_c8", "sad_c8", "<=", 1.05),
]

# (MB of 0xFF, variant, expected)
OVERFLOW = [("200", "dp1", "exact"), ("300", "dp1", "WRONG"), ("1000", "dp4", "exact"),
            ("1100", "dp4", "WRONG"), ("2100", "sad1", "exact")]


def check(lines):
    """lines: one CPU's output. Returns [(name, value or None, ok or None)]."""
    rows, ports, over = {}, {}, {}
    for f in (line.split() for line in lines):
        if len(f) == 4 + len(NAMES) and f[0] in ("sum", "peak"):
            rows[f[0], f[1], int(f[2]), f[3]] = dict(zip(NAMES, map(float, f[4:])))
        elif len(f) == 3 and f[0] == "ports" and f[2] != "-":
            ports[f[1]] = float(f[2])
        elif f[:1] == ["overflow"]:
            over[f[1]] = dict(x.split("=") for x in f[5:])

    def judge(name, value, op, limit):
        ok = None if value is None else value >= limit if op == ">=" else value <= limit
        return name, value, ok

    out = []
    for row, variant, base_row, base, op, limit in CHECKS:
        what = "rate" if row[0] == "peak" else "time"
        where = f"{row[0]} {row[1]}+{row[2]}" + (f" {row[3]} KB" if row[0] == "sum" else "")
        other = f"{base}+{base_row[2]}" if base_row != row else base
        value = rows[row][variant] / rows[base_row][base] if row in rows and base_row in rows else None
        out.append(judge(f"{where}: {variant}/{other} {what} {op} {limit}", value, op, limit))
    for loop, base, op, limit in PORTS:
        value = ports.get(loop)
        if base:
            value = value / ports[base] if value and base in ports else None
        name = f"{loop}{'/' + base if base else ''} instructions/cycle {op} {limit}"
        out.append(judge(name, value, op, limit))
    for mb, variant, expected in OVERFLOW:
        got = over.get(mb, {}).get(variant)
        out.append((f"{mb} MB of 0xFF: {variant} is {expected}", None, None if got is None else got == expected))
    return out
