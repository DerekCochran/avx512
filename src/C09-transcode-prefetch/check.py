"""Assertions behind claim C09: software prefetch and masked loads in a variable-advance fold loop."""

NAMES = ("none", "none2", "sz4", "r256", "r512", "r1024", "r2048", "r4096", "w512", "w1024", "w4096", "rw1024")


def check(lines):
    """lines: one CPU's output. Returns [(name, value or None, ok or None)]."""
    stream, calls, perf = {}, {}, {}
    for f in (line.split() for line in lines):
        # stream rows at the non-congruent destination offset (2112), source offset 0
        if len(f) == 6 + len(NAMES) and f[0] == "stream" and f[4:6] == ["2112", "0"]:
            stream[f[1], f[2], int(f[3])] = dict(zip(NAMES, map(float, f[6:])))
        elif len(f) == 6 + len(NAMES) and f[0] == "calls":
            calls[f[1], int(f[3]), f[4]] = dict(zip(NAMES, map(float, f[6:])))
        elif len(f) == 8 and f[0] == "perf":
            perf[f[1], f[2], int(f[3]), f[4]] = None if f[6] == "-" else float(f[6])

    out = []

    def judge(name, value, low=None, high=None):
        ok = None if value is None else (low is None or value >= low) and (high is None or value <= high)
        limit = f">= {low}" if high is None else f"<= {high}" if low is None else f"in {low}..{high}"
        out.append((f"{name} {limit}", value, ok))

    def ratio(table, a, va, b, vb):
        return table[a][va] / table[b][vb] if a in table and b in table else None

    def gain(load, mode, kb, variant, low=None, high=None):
        row = (load, mode, kb)
        judge(f"{load} {mode} {kb} KB: {variant}/none", ratio(stream, row, variant, row, "none"), low, high)

    for kb in (512, 16384):
        gain("masked", "u49_64", kb, "r1024", low=1.12)
        gain("masked", "u49_64", kb, "sz4", low=1.12)
        gain("masked", "u49_64", kb, "w1024", high=1.01)
    gain("masked", "u49_64", 262144, "r1024", low=1.6)
    gain("masked", "const", 262144, "r1024", low=1.3)
    for load in ("masked", "plain"):
        gain(load, "u49_64", 16, "r1024", high=1.05)
        gain(load, "u1_8", 16384, "r1024", high=1.08)
    for kb in (16, 512, 16384):
        gain("plain", "const", kb, "r1024", low=0.95, high=1.05)
    gain("plain", "u49_64", 512, "r1024", low=1.03)
    gain("plain", "u49_64", 16384, "r1024", high=1.06)
    gain("plain", "u49_64", 262144, "r1024", high=1.1)
    gain("plain", "u8_23", 262144, "r1024", low=1.1)

    for kb, limit in ((16, 0.94), (512, 0.86), (16384, 0.8), (262144, 0.65)):
        value = ratio(stream, ("masked", "u49_64", kb), "none", ("plain", "u49_64", kb), "none")
        judge(f"u49_64 {kb} KB no prefetch: masked/plain rate", value, high=limit)

    for load, variant, low, high in (("masked", "sz4", None, 0.65), ("plain", "sz4", 0.85, None)):
        row = (load, 262144, "65536")
        judge(f"{load} 64 KB calls, 256 MB set: {variant}/none time", ratio(calls, row, variant, row, "none"),
              low, high)
    # prefetching past the end of short random strings costs
    row = ("masked", 16384, "64")
    judge("masked 64 B calls, 16 MB set: sz4/none time", ratio(calls, row, "sz4", row, "none"), low=1.04)

    for load, variant, low, high in (("masked", "none", 1.9, None), ("masked", "r1024", None, 1.1),
                                     ("plain", "none", None, 1.4)):
        judge(f"{load} u49_64 512 KB {variant}: L1 demand fills per 64 B", perf.get((load, "u49_64", 512, variant)),
              low, high)
    return out
