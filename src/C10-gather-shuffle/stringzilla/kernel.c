/* U6: one object per variant, KERNEL names it. run.sh picks the header copy. */
#include <stringzilla/utf8_linebreaks/icelake.h>

size_t KERNEL(char const *text, size_t length, size_t *lengths, size_t capacity) {
    sz_size_t count = 0;
    sz_utf8_linebreaks_icelake(text, length, lengths, capacity, &count, STRINGZILLA_NULL);
    return count;
}
