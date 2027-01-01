"""Assertions behind claim C10: table lookups in a loop body that also does cross-lane shuffles."""

DENSE = ("none", "gather", "set", "stk", "perm")
SPARSE = ("mgather", "cge", "loop", "set", "ins")
L1 = (1024, 16384)


def check(lines):
    """lines: one CPU's output. Returns [(name, value or None, ok or None)]."""
    dense, sparse, probes = {}, {}, {}
    for f in (line.split() for line in lines):
        if f[:1] == ["dense"]:
            cols = ("gather", "set") if f[2] == "byte" else DENSE
            dense[f[1], f[2], int(f[3]), int(f[4])] = dict(zip(cols, map(float, f[5:])))
        elif f[:1] == ["sparse"]:
            sparse[f[1], int(f[2]), int(f[3]), int(f[4])] = dict(zip(SPARSE, map(float, f[5:])))
        elif f[:1] == ["probe"]:
            probes[f[1]] = [float(x) for x in f[2:]]

    out = []

    def ratio(name, table, key, a, b, op, limit, base_key=None):
        base_key = base_key or key
        value = table[key][a] / table[base_key][b] if key in table and base_key in table else None
        ok = None if value is None else value >= limit if op == ">=" else value <= limit
        out.append((f"{name}: {a}/{b} {op} {limit}", value, ok))

    for size in L1:
        where = f"par {size} B"
        # Light shuffle work: gather is a little ahead of 16 scalar loads.
        for s in (0, 4, 16):
            ratio(f"{where} {s} vpermb", dense, ("par", "dword", s, size), "gather", "set", "<=", 0.93)
        # Shuffle-bound: gather adds shuffle-side cost; assembling through the stack adds little.
        key = ("par", "dword", 64, size)
        ratio(f"{where} 64 vpermb", dense, key, "gather", "none", ">=", 1.12)
        ratio(f"{where} 64 vpermb", dense, key, "gather", "set", ">=", 1.0)
        ratio(f"{where} 64 vpermb", dense, key, "gather", "stk", ">=", 1.08)
        for shape in ("par", "ser"):
            for s in (0, 16, 64):
                ratio(f"{shape} {size} B {s} vpermb", dense, (shape, "dword", s, size), "gather", "set", "<=", 1.12)
    for size in (64, 128, 256, 512, 1024):
        for shape in ("par", "ser"):
            for s in (0, 16, 64):
                ratio(f"{shape} {size} B {s} vpermb", dense, (shape, "dword", s, size), "perm", "gather", "<=", 0.97)
    # Byte table, scale-1 gather.
    for s in (4, 16):
        ratio(f"par byte 16384 B {s} vpermb", dense, ("par", "byte", s, 16384), "gather", "set", "<=", 0.93)
    # Beyond every L3, scalar loads win.
    for s in (0, 16, 64):
        ratio(f"par 256 MB {s} vpermb", dense, ("par", "dword", s, 256 << 20), "set", "gather", "<=", 0.85)
    # Sparse lanes.
    for s in (0, 16):
        where = f"sparse par 16 KB {s} vpermb"
        for k in (1, 4, 8):
            ratio(f"{where}, {k} set", sparse, ("par", k, s, 16384), "cge", "mgather", ">=", 1.15)
        for k in (1, 4):
            ratio(f"{where}, {k} set", sparse, ("par", k, s, 16384), "ins", "mgather", "<=", 0.8)
        ratio(f"{where}, 16 set", sparse, ("par", 16, s, 16384), "ins", "mgather", ">=", 1.3)
        ratio(f"{where}, 1 set vs 0", sparse, ("par", 1, s, 16384), "loop", "loop", ">=", 2.0, ("par", 0, s, 16384))
    ratio("sparse par 16 KB 16 vpermb, 8 set", sparse, ("par", 8, 16, 16384), "cge", "mgather", ">=", 1.8)

    for name, column, op, limit in (("gather", 1, ">=", 16), ("set", 1, ">=", 30), ("loop", 2, ">=", 0.9),
                                    ("ins", 2, "<=", 0.1)):
        value = probes[name][column] if name in probes else None
        ok = None if value is None else value >= limit if op == ">=" else value <= limit
        what = "load dispatches" if column == 1 else "failed forwards"
        out.append((f"probe: {name} {what} {op} {limit}", value, ok))
    return out
