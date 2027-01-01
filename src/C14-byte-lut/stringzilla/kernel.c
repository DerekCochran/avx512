/* One object per variant: KERNEL names it, FAMILY_* picks the function, run.sh adds the VAR_* macro. */
#include <stringzilla/utf8_graphemes/icelake.h>
#include <stringzilla/utf8_sentences/icelake.h>
#include <stringzilla/utf8_tokens/icelake.h>
#include <stringzilla/utf8_wordbreaks/icelake.h>

/* Segment lengths (delimiters: match offsets) into `out`; `extra` gets the delimiter match lengths. */
size_t KERNEL(char const *text, size_t length, size_t *out, size_t *extra, size_t capacity) {
    sz_size_t count = 0;
#if defined(FAMILY_GRAPHEMES)
    sz_utf8_graphemes_icelake(text, length, out, capacity, &count, STRINGZILLA_NULL);
#elif defined(FAMILY_SENTENCES)
    sz_utf8_sentences_icelake(text, length, out, capacity, &count, STRINGZILLA_NULL);
#elif defined(FAMILY_WORDS)
    sz_utf8_wordbreaks_icelake(text, length, out, capacity, &count, STRINGZILLA_NULL);
#else
    sz_size_t consumed = 0;
    sz_utf8_delimiters_icelake(text, length, out, extra, capacity, &count, &consumed, STRINGZILLA_NULL);
#endif
    (void)extra;
    return count;
}
