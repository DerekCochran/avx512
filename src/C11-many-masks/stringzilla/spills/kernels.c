/* Forces out the AVX-512 kernels whose stack traffic run.sh counts. */
#include <stringzilla/utf8_graphemes.h>
#include <stringzilla/utf8_runes.h>
#include <stringzilla/utf8_wordbreaks.h>

void *kernels[] = {(void *)sz_utf8_decode_icelake, (void *)sz_utf8_graphemes_icelake,
                   (void *)sz_utf8_wordbreaks_icelake};
