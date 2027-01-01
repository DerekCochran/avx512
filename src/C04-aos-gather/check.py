"""Assertions behind claim C04: gather against scalar and load+permute, and per-gather load counts."""

NAMES = ("scalar", "perm", "gather")
FIELDS = ("all2", "all3", "all4", "rgb")


def peak(config, align=0):
    n = {"all2": "2048", "all3": "1365", "all4": "1024", "rgb": "5461", "one2": "2048", "one4": "1024",
         "one16": "256"}[config]
    return ("peak", config, n, align, "-")


# (row, variant, baseline row, baseline, op, limit). A row is (kind, config, len, align, set_KB);
# peak rows hold GB/s (higher is faster), split rows ns/call (lower is faster).
CHECKS = []
for c in FIELDS:
    CHECKS += [(peak(c), "gather", peak(c), "perm", "<=", 0.3),
               (peak(c, 1), "gather", peak(c, 1), "perm", "<=", 0.5),
               (peak(c, 1), "perm", peak(c), "perm", "<=", 0.7)]
    for n, kb in (("64", "16"), ("4096", "512")):
        row = ("split", c, n, 0, kb)
        CHECKS.append((row, "gather", row, "perm", ">=", 2.5))
for c in ("all2", "all3", "all4"):
    CHECKS.append((peak(c), "gather", peak(c), "scalar", "<=", 0.8))
for c in ("one2", "one4"):
    row = ("split", c, "4096", 0, "512")
    CHECKS += [(peak(c), "gather", peak(c), "perm", "<=", 0.3), (row, "gather", row, "perm", ">=", 1.5)]
# The limit of the rule: at stride 16 gather sometimes wins.
CHECKS += [(peak("one16", 1), "gather", peak("one16", 1), "perm", ">=", 0.95),
           (("split", "one16", "64", 0, "512"), "gather", ("split", "one16", "64", 0, "512"), "perm", "<=", 0.9),
           (("split", "all4", "1", 0, "16"), "perm", ("split", "all4", "1", 0, "16"), "scalar", ">=", 1.5)]


def check(lines):
    """lines: one CPU's output. Returns [(name, value or None, ok or None)]."""
    rows, probes = {}, {}
    for f in (line.split() for line in lines):
        if len(f) == 5 + len(NAMES) and f[0] in ("split", "peak"):
            rows[f[0], f[1], f[2], int(f[3]), f[4]] = dict(zip(NAMES, map(float, f[5:])))
        elif len(f) == 5 and f[0] == "probe":
            probes[f[1]] = [None if x == "-" else float(x) for x in f[2:]]

    def judge(name, value, op, limit):
        ok = None if value is None else value >= limit if op == ">=" else value <= limit
        return name, value, ok

    out = []
    for row, variant, base_row, base, op, limit in CHECKS:
        kind, config, n, align, kb = row
        what = "rate" if kind == "peak" else "time"
        where = f"{kind} {config} {n}+{align}" + (f" {kb} KB" if kind == "split" else "")
        other = f"{base}+{base_row[3]}" if base_row != row else base
        value = rows[row][variant] / rows[base_row][base] if row in rows and base_row in rows else None
        out.append(judge(f"{where}: {variant}/{other} {what} {op} {limit}", value, op, limit))
    cycles = {k: v[0] for k, v in probes.items()}
    for g in ("gather_seq", "gather_same"):
        value = cycles[g] / cycles["load"] if cycles.get(g) and cycles.get("load") else None
        out.append(judge(f"probe: {g}/load cycles >= 10", value, ">=", 10))
        loads = probes.get(g, [None] * 3)[2]
        out.append((f"probe: {g} load dispatches = 16", loads, None if loads is None else abs(loads - 16) < 0.1))
    return out
