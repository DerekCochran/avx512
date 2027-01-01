/* H8: one object per variant, KERNEL names it. run.sh picks the header copy and H08_VARIANT. */
#include <stringzilla/intersect/icelake.h>

sz_status_t KERNEL(sz_strings_view_t const *a, sz_strings_view_t const *b, sz_size_t *count, sz_size_t *a_positions,
                   sz_size_t *b_positions, sz_allocator_t *allocator) {
    return sz_intersect_icelake(a, b, 0, count, a_positions, b_positions, allocator, STRINGZILLA_NULL);
}
