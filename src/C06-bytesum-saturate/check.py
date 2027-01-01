"""Assertions behind claim C06: lane semantics, exact ranges, vpdpbusd/vpdpbusds speed, two-cursor shape."""

NAMES = ("sad4", "dp1", "dps1", "dp4", "dps4", "two_sad", "two_dp", "two_dps")

# (acc, a, b) -> (vpdpbusd, vpdpbusds) for one lane of the result.
LANES = {
    ("0", "255", "1"): ("1020", "1020"),
    ("0", "1", "255"): ("-4", "-4"),
    ("2147482628", "255", "1"): ("-2147483648", "2147483647"),
    ("-2147483648", "255", "128"): ("2147353088", "-2147483648"),
}

# (kernel, last exact length of 0xFF, next tested length)
LIMITS = [
    ("dp1_r32", 8421504, 8421505),
    ("two_dp", 16843008, 16843264),
    ("two_dps", 16843008, 16843264),
    ("dps1", 134744064, 134744128),
    ("dp1", 269488128, 269488192),
    ("dps4", 538976256, 538976320),
    ("dp4", 1077952512, 1077952576),
]

# (row, variant, baseline, low, high) on variant/baseline; peak rows hold GB/s, sum rows ns/call.
PEAK = ("peak", "16384", 0, "-")
CHECKS = [
    (PEAK, "dps1", "dp1", 0.85, 1.15),
    (PEAK, "dps4", "dp4", 0.9, 1.1),
    (PEAK, "two_dps", "two_dp", 0.9, 1.1),
    (PEAK, "two_dps", "sad4", 0.0, 0.75),
    (PEAK, "two_dps", "two_sad", 0.0, 0.8),
    (("sum", "4096", 0, "16"), "two_dps", "sad4", 1.1, 9.0),
]


def check(lines):
    """lines: one CPU's output. Returns [(name, value or None, ok or None)]."""
    rows, ports, lanes, limits = {}, {}, {}, {}
    for f in (line.split() for line in lines):
        if len(f) == 4 + len(NAMES) and f[0] in ("sum", "peak"):
            rows[f[0], f[1], int(f[2]), f[3]] = dict(zip(NAMES, map(float, f[4:])))
        elif len(f) == 3 and f[0] == "ports" and f[2] != "-":
            ports[f[1]] = float(f[2])
        elif f[:1] == ["lane"]:
            lanes[tuple(f[1:4])] = tuple(f[4:])
        elif f[:1] == ["limit"]:
            limits[int(f[1])] = dict(x.split("=") for x in f[2:])

    out = []
    for key, want in LANES.items():
        got = lanes.get(key)
        out.append((f"lane acc={key[0]} a={key[1]} b={key[2]}", None, None if got is None else got == want))
    for kernel, last, beyond in LIMITS:
        a, b = limits.get(last, {}).get(kernel), limits.get(beyond, {}).get(kernel)
        ok = None if a is None or b is None else a == "exact" and b != "exact"
        out.append((f"{kernel} exact at {last}, wrong at {beyond}", None, ok))
    for chain in ("c1", "c8"):
        a, b = ports.get(f"dps_{chain}"), ports.get(f"dp_{chain}")
        value = a / b if a and b else None
        ok = None if value is None else 0.9 <= value <= 1.1
        out.append((f"dps_{chain}/dp_{chain} instructions/cycle 0.9..1.1", value, ok))
    for row, variant, base, low, high in CHECKS:
        value = rows[row][variant] / rows[row][base] if row in rows else None
        what = "rate" if row[0] == "peak" else "time"
        ok = None if value is None else low <= value <= high
        out.append((f"{row[0]} {row[1]}+{row[2]}: {variant}/{base} {what} {low}..{high}", value, ok))
    return out
