# B01: `rfind` misses overlapping suffixes for needles over 256 bytes

Observation B1 in [stringzilla-observations.md](../../tmp/stringzilla-observations.md). This checks StringZilla itself, not a claim in the agent file, so `run_all.sh` does not run it.

**Finding:** confirmed in `sz_rfind_with_suffix_` (`include/stringzilla/find/serial.h`) at `10b12748`. After a suffix hit whose prefix did not match, the next search dropped `suffix_length` bytes too many, so an overlapping match was missed. Serial, Westmere and Haswell were affected; Skylake has its own search.

**Fix:** branch `fix/rfind-overlapping-suffix` in StringZilla, with a regression case in `check_find_unit_` (`test/cross.hpp`).

**Run:** `./run.sh` (writes `results.local.txt`; the baseline with the fix is `results.txt`). `SZ=/path/to/StringZilla` picks another checkout. Without the fix it ends in `FAIL`.

## Coverage
- Kernels: `sz_rfind_serial`, `_westmere`, `_haswell`, `_skylake`, built header-only with `STRINGZILLA_DEBUG` 0 and 1.
- Buffers sit between inaccessible pages.
- Needles of 255–513 bytes at every match position, with no, one and two matches, using bytes 0x00, 0x7F, 0x80 and 0xFF.
- Needles of 1–10 bytes with haystacks of 0–200 bytes at all alignments.
- 200,000 random periodic inputs.
- Not covered: NEON and other non-x86 backends, Clang, speed.
