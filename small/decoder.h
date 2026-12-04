#pragma once
#include <stdint.h>
#if defined(__SYNTHESIS__) || defined(BONSAI_RTL_TYPE)
#include <ap_int.h>
using Word = ap_uint<128>;
#else
using Word = unsigned __int128;
#endif
constexpr unsigned Hidden=2048, Feed=6144, Vocab=151669, Context=256;
// EOG IDs in the pinned GGUF, as resolved by llama_vocab_is_eog.
static inline bool end_of_generation(unsigned id) {
    return id==128247 || id==151643 || id==151645 || (id>=151662 && id<=151664);
}
extern "C" void bonsai_decode(Word *p0, Word *p1, Word *p2, Word *p3,
                              unsigned start, unsigned prompt, unsigned generate);
