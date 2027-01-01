---
name: stringzilla-bugs
description: Bug notes, not an agent.
user-invocable: false
disable-model-invocation: true
---
# StringZilla Bugs (to fix later)

Found in `wiki-cast/include/stringzilla` at commit `5367805`. Reproduced with `gcc-14` unless marked "not run"; none fixed. Suggested fixes are untested.

## Upstream recheck

Checked against the active StringZilla checkout at `/home/djc/git/StringZilla`, commit `71e4ca7a`.
StringZilla now uses its new API layout under `c/stringzilla/` and split implementation headers under
`include/stringzilla/`; this checkout is substantially reorganized, so some of the original findings
no longer map directly to the same code.

Confirmed fixed upstream:
- Bug 1: `sz_order_skylake_` now masks the comparison to bytes valid in both strings.
- Bug 5: `sz_bytesum_haswell_` casts huge-buffer head/tail bytes to `sz_u8_t`.
- Bug 7: intersection allocation now passes `allocator->handle` and frees the temporary table.
- Bug 13: sort backends have explicit small/zero-count handling in the revised API.
- Bug 17, 18, 19 and 21-style UTF-8 changes: the uncased and rune implementations were reorganized
  and contain new explicit safety/alarm and unpacking logic.

Still present or not clearly fixed in the upstream source:
- Bug 2: Skylake substring tails still mask loads, and candidates still need to respect the valid candidate mask. The revised find backend adds `matches_m64 &= load_mask_m64`, but short needles
  (`n_length <= 3`) still bypass full candidate verification.
- Bug 3: verify the replacement reverse-search implementation before closing.
- Bug 4: compare incremental and one-shot hash state behavior in `include/stringzilla/hash/` tests.
- Bug 23: whitespace range handling must be rechecked because the UTF-8 implementation is split across linebreak, token, and rune backends.

Everything below describes the older `wiki-cast` import. Statuses marked "still present" refer to
code at commit `5367805` unless the upstream recheck explicitly says otherwise.

## 1. `sz_order_skylake`: wrong order for unequal lengths
- **File:** `compare.h`, tail path of `sz_order_skylake`.
- **Repro:** `sz_order_skylake("abc", 3, "abcd", 4)` returns `1` (greater); `sz_order_serial` returns `-1` (less).
- **Cause:** it compares the union of both zero-filled masked loads, then reads `a[first_diff]` past the end of the shorter string.
- **Fix:** compare only the common bytes (`ma & mb`); if they all match, order by length.

## 2. `sz_find_skylake` / `sz_rfind_skylake`: false match past the end
- **File:** `find.h`, tail block of both functions.
- **Repro:** haystack `"abc"` (length 3), needle two NUL bytes. Expected no match; `find` returns offset 2, `rfind` offset 63.
- **Cause:** the tail loads are masked but the three `cmpeq` are not, so NUL anchor bytes match the zero-fill. With `n_length <= 3` there is no verification step. Longer needles also pass out-of-range candidates to `sz_equal_skylake`.
- **Fix:** apply `mask` to the tail compares (`_mm512_mask_cmpeq_epi8_mask`).

## 3. `sz_rfind_serial`: out-of-bounds read for needles over 256 bytes
- **File:** `find.h`, `sz_rfind_with_suffix_`.
- **Repro:** needle = `'b'` + 299 × `'a'`; haystack = the needle + one more `'a'` (length 301). Expected offset 0; returns a pointer 320 bytes *before* the haystack. ASan reports a buffer overflow.
- **Cause:** after a failed prefix check, `h_length = remaining - 1` drops the suffix length. This skips overlapping suffix occurrences and can leave `h_length < suffix_length`, which underflows `h_length - n_length` in the Horspool loop.
- **Fix:** `h_length = remaining + suffix_length - 1`. The `remaining < prefix_length` check above guarantees the next search is still at least `suffix_length` long.
- **Also affects:** backends that fall back to `sz_rfind_serial` (Westmere, Haswell, NEON).

## 4. `sz_hash_state_digest_*`: streaming hash ignores trailing bytes
- **File:** `hash.h`, all `_update_` / `_digest_` pairs (reproduced on serial, Westmere, Skylake, Ice).
- **Repro:** for lengths 0–300, one `update` + `digest` differs from `sz_hash` at 234 lengths, first at 64. Two 100-byte inputs differing only in the last byte collide. The API promises one-shot and incremental results match.
- **Cause:** for `ins_length >= 64`, digest folds only `aes`/`sum`; a partial block left in `ins` is never absorbed. At exactly 64, `update` absorbs the block as full state, but one-shot uses the 4-round minimal state.
- **Fix:** on a copy of the state, zero `ins` past `ins_length % 64` (it holds stale bytes) and absorb it. At exactly 64, rebuild the minimal state from `key` and feed it the four 16-byte parts of `ins`.

## 5. `sz_bytesum_haswell`: wrong sum above 1 MiB
- **File:** `hash.h`, unaligned head/tail of the `is_huge` branch.
- **Repro:** 2 MiB + 5 bytes of mixed values, offset 3: returns `267382510`; serial returns `267387374`.
- **Cause:** adds `char` values, so bytes >= 128 are negative where `char` is signed.
- **Fix:** read through `sz_u8_t const *`.

## 6. `hash.h` does not compile on its own (C)
- **Repro:** include only `stringzilla/hash.h` with `gcc-14`: implicit declaration of `sz_equal` in `sz_hash_state_equal`.
- **Fix:** include `compare.h`.

## 7. `sz_sequence_intersect_*`: hash table is never freed
- **File:** `intersect.h`, serial and Ice (SVE falls back to serial).
- **Repro:** pass a counting allocator; each call with two non-empty sequences leaves one allocation live (5950 of 5950).
- **Cause:** `alloc->allocate` has no matching `alloc->free`.
- **Fix:** before returning, `alloc->free(table_positions, hash_table_slots * bytes_per_entry, alloc->handle)`.
- **Also:** check the allocator's last argument. The `allocate` calls pass `alloc`, not `alloc->handle`, so custom allocators get the wrong context (seen in the source, not run).
- **Docs:** the usage example passes `sz_join_inner_strict_k`, which is not a parameter.

## 8. `sz_lookup_init_upper`: swaps case instead of uppercasing
- **File:** `memory.h`, `upped` table.
- **Repro:** `"Hello, World"` becomes `"hELLO, wORLD"`; `lut[0xE0]` stays `0xE0`.
- **Cause:** row 64–95 and the last four rows (192–255) are copied from the lowercase table.
- **Fix:** make row 64–95 identity; in 192–255 map `0xE0..0xFE` (except `0xF7`) down by 32 and leave the rest unchanged.

## 9. `sz_lookup_sve`: LUT truncated below 512-bit vectors (not run)
- **File:** `memory.h`, `sz_lookup_sve`.
- **Cause:** each 64-byte quarter is loaded into one vector. With 128/256-bit SVE it holds 16/32 bytes, and `svtbl` returns 0 for higher indices.
- **Fix:** use vector-length-agnostic sub-tables, or require `svcntb() >= 64` and fall back otherwise.

## 10. `sz_copy_skylake`: no fence after non-temporal stores (not run)
- **File:** `memory.h`, `is_huge` branch.
- **Cause:** `_mm512_stream_si512` with no `_mm_sfence()`, so another thread can see a "ready" flag before the data.
- **Fix:** `_mm_sfence()` after the loop.

## 11. `sz_sequence_argsort_*` / `sz_pgrams_sort_*`: custom allocator gets the wrong context
- **File:** `sort.h`, every `alloc->allocate` / `alloc->free` call (serial argsort, Skylake, SVE).
- **Repro:** `sz_memory_allocator_init_fixed` with a 64 KiB buffer, then `sz_sequence_argsort_skylake` on 64 strings: returns `sz_bad_alloc_k` at `-O2`, segfaults in the ASan/UBSan build.
- **Cause:** passes `alloc` instead of `alloc->handle`. Same as the note in #7.
- **Fix:** pass `alloc->handle`.

## 12. `sz_sequence_argsort_*`: stack overflow on long shared prefixes
- **File:** `sort.h`, `_next_pgrams_` functions (reproduced on Skylake).
- **Repro:** 64 identical strings of 1,000,000 bytes, 8 MiB stack: segfault. 100,000 bytes passes.
- **Cause:** one recursion level per 7 common bytes, so depth is controlled by the input.
- **Fix:** explicit work stack, or loop when the whole range is one tied group and recurse otherwise (the latter still allows adversarial depth).

## 13. `sz_pgrams_sort_skylake` / `_sve`: `count == 0` reports allocation failure
- **File:** `sort.h` (SVE not run).
- **Repro:** `count = 0`, `alloc = NULL`: returns `sz_bad_alloc_k`; serial returns success.
- **Cause:** the default allocator returns `NULL` for length 0.
- **Fix:** return `sz_success_k` early for `count == 0`.
- **Docs:** `sort.h` also advertises `sz_sequence_argsort_stabilize`, which was not found in the headers.

Bugs #14–#20 are in `utf8_case.h`. In the repros, `find(haystack, needle)` means `sz_utf8_case_insensitive_find_*`; offsets and lengths are bytes.

## 14. Serial find: match starts before the haystack
- **Where:** `sz_utf8_case_insensitive_find_3folded_serial_`.
- **Repro:** `find("ßß", "sß")` returns offset -2, length 6 (expected 0, 4); `find("ssß", "sss")` returns -1, 5 (expected 0, 4). Ice shares the `sss` failure.
- **Cause:** when `match_at_012` and `match_at_123` both hit, `back_for_last` adds the previous rune's length twice.
- **Fix (tested on these repros):** `(match_at_012 | match_at_123) * haystack_last_rune_length`.

## 15. Cased letters treated as caseless
- **Where:** `sz_rune_is_case_invariant_` (serial and Ice).
- **Repro:** `find("Ⅰ", "ⅰ")` and `find("Ⓐ", "ⓐ")` find nothing; expected offset 0.
- **Cause:** fold *targets* are not excluded, so search falls back to byte-exact. Review listed U+214E, U+2170–217F, U+2184, U+24D0–24E9, U+1D79, U+1D7D, U+1D8E, U+10D70–10D85, U+16EBB–16ED3.
- **Fix:** exclude them from the invariant set.

## 16. Ice find: Central European / Vietnamese folds have wrong parity
- **Where:** `..._central_europe_fold_*`, `..._vietnamese_fold_*` (naive and efficient), plus the safety profile.
- **Repro:** serial finds these, Ice doesn't: needle `ĺxyzw` in itself; `źạncd` in itself; `ƃạncd` in `Ƃạncd`. False positive: `find("ạİ", "ạı")` matches on Ice only.
- **Cause:** "even byte + 1" is applied where uppercase is odd (C4 B9–BE, C5 B9–BE) or to İ (C4 B0). The profile admits all C6 letters, but the kernel folds only Ơ and Ư.
- **Fix:** handle the odd ranges, exclude C4 B0/B8, and narrow the safe C6 set.

## 17. Ice find: folds that change the lead byte are missed
- **Repro:** `find("Ÿxyzw", "ÿxyzw")` and `find("ạĿ", "ạŀ")`: serial 0, Ice none.
- **Cause:** C5 B8 → C3 BF and C4 BF → C5 80 are neither folded nor alarmed (Western, Central, Vietnamese).
- **Fix:** rewrite both bytes, alarm, or mark `ÿ`/`ŀ` unsafe.

## 18. Ice find: alarms miss characters folding into the kernel's alphabet
- **Repro:** `find("ᲀxyzw", "вxyzw")` and `find("ϴxyzw", "θxyzw")`: serial 0, Ice none.
- **Cause:** Cyrillic has no handling for U+1C80–1C88 (E1 B2 8x); the Greek alarm omits CF B4.
- **Fix:** add both to the alarms.
- Also from review, not re-run: the Greek fold maps unassigned U+03A2 to `σ`.

## 19. `sz_utf8_case_invariant_ice` disagrees with serial
- **Repro:** `ꬰ` (U+AB30): serial false, Ice true. `→`: serial true, Ice false.
- **Cause:** Ice doesn't reject `EA AC`, and is conservative across many other blocks.
- **Fix:** reject `EA AC`; on other rejections fall back to serial, or document the difference.
- Also from review, not verified: the vector Fullwidth, Latin Extended Additional and Georgian branches in `sz_utf8_case_fold_ice` look unreachable (output still matches serial).

## 20. `utf8_case.h` does not compile on its own (C, Ice enabled)
- **Repro:** include only `stringzilla/utf8_case.h`: implicit declaration of `sz_utf8_unpack_chunk_ice`.
- **Fix:** include `utf8.h`.

Bugs #21–#25 are in `utf8.h`.

## 21. `sz_utf8_unpack_chunk_ice`: 3-byte runs capped at 5 (performance)
- **Repro:** 20 CJK characters: one call unpacks 5 (expected 16). Output stays correct.
- **Cause:** typo in `permute_indices`: `0x40111010` picks bytes 16,16,17 for the sixth character.
- **Fix (tested on a scratch copy):** `0x4011100F`; then 16 per call and the differential test still matches serial.

## 22. `sz_utf8_unpack_chunk_serial`: out-of-bounds read on a truncated sequence
- **Repro:** 2-byte allocation `"a\xE4"`: ASan heap-buffer-overflow. Ice reaches this through its serial fallback.
- **Cause:** `sz_rune_parse` reads the whole sequence before `src + rune_length > src_end` is checked.
- **Fix:** derive the length from the lead byte and check bounds before parsing.

## 23. Whitespace search accepts U+200B–U+200D
- **Repro:** `sz_utf8_find_whitespace_serial` matches all three; the header docs say they are excluded.
- **Cause:** range `E2 80 80..8D` should end at `8A`. Same range in Haswell, Ice, NEON and the SVE2 `e280_third_bytes` set (seen in source).
- **Fix:** end the range at `8A` in every backend.

## 24. `sz_utf8_unpack_chunk_ice`: `ctz(0)`
- **Repro:** 64 bytes of complete 2-byte sequences, UBSan: "passing zero to ctz()". No wrong output seen.
- **Cause:** `sz_u64_ctz(~is_valid_mixed12 | ~load_mask)` with a full valid block; GCC's version is `__builtin_ctzll`.
- **Fix:** use `_tzcnt_u64` here.

## 25. Smaller items
- `sz_utf8_unpack_chunk` is declared in `utf8.h` but its static dispatcher is in `utf8_case.h`: including only `utf8.h` fails to link (reproduced).
- `sz_utf8_find_whitespace_neon` (performance, not run): `prefix_byte_cmp` includes `one_byte_cmp`, so the one-byte early return can never trigger.
