"""Assertions behind claim C14: byte tables of 16-256 entries looked up in registers."""

L1, L2, DRAM = 16, 512, 262144


def check(lines):
    """lines: one CPU's output. Returns [(name, value or None, ok or None)]."""
    rows = {}
    for f in (line.split() for line in lines):
        if f[:1] in (["set"], ["len"], ["mix"]):
            key = (f[0], int(f[1]), int(f[3]) if f[0] != "len" else int(f[2]))
            rows[key] = dict(zip(("reg", "split", "gather", "scalar"), map(float, f[4:])))

    out = []

    def ratio(name, key, a, b, op, limit):
        value = rows[key][a] / rows[key][b] if key in rows else None
        ok = None if value is None else value >= limit if op == ">=" else value <= limit
        out.append((f"{name}: {a}/{b} {op} {limit}", value, ok))

    for size in (16, 64, 128, 256):
        for where, set_kb, limit in (("L1", L1, 20), ("L2", L2, 10), ("DRAM", DRAM, 2.5)):
            ratio(f"{size} entries, {where}", ("set", size, set_kb), "scalar", "reg", ">=", limit)
        for set_kb in (L1, L2):
            ratio(f"{size} entries, {set_kb} KB", ("set", size, set_kb), "gather", "scalar", ">=", 0.95)
        ratio(f"{size} entries, 1 B calls", ("len", size, 1), "scalar", "reg", "<=", 1.05)
        ratio(f"{size} entries, 8 B calls", ("len", size, 8), "scalar", "reg", ">=", 1.15)
        ratio(f"{size} entries, 64 B calls", ("len", size, 64), "scalar", "reg", ">=", 6)
        ratio(f"{size} entries, mixed 0-256 B", ("mix", size, L1), "scalar", "reg", ">=", 7)
    for size in (128, 256):
        ratio(f"{size} entries, L1", ("set", size, L1), "split", "reg", ">=", 1.2)
        ratio(f"{size} entries, DRAM", ("set", size, DRAM), "split", "reg", "<=", 1.15)
    return out
