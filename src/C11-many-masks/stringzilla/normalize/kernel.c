/* One object per variant, KERNEL(isa) names the symbols. run.sh picks the header copies. */
/* Hides a table address from gcc, so the load stays inside the loop. */
#define OPAQUE(table)                        \
    ({                                       \
        void const *p_ = (table);            \
        __asm__ volatile("" : "+r"(p_));     \
        p_;                                  \
    })

#include <stringzilla/utf8_normalize/icelake.h>
#include <stringzilla/utf8_normalize/skylake.h>

char const *KERNEL(icelake)(char const *text, size_t length, sz_normal_form_t form) {
    sz_cptr_t match = 0;
    sz_utf8_find_denormalized_icelake(text, length, form, &match, STRINGZILLA_NULL);
    return match;
}

char const *KERNEL(skylake)(char const *text, size_t length, sz_normal_form_t form) {
    sz_cptr_t match = 0;
    sz_utf8_find_denormalized_skylake(text, length, form, &match, STRINGZILLA_NULL);
    return match;
}
