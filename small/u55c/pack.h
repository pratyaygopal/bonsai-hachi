#pragma once
#include "hbm.h"
#include <array>
#include <cstring>

constexpr size_t BankBytes=size_t(layout::KV)*sizeof(Word)/4;
static_assert(sizeof(WeightBeat)==32,"host packing requires 256-bit beats");

// base and end are 128-bit word addresses in the original checkpoint.
inline void split_weights(const Word *image,const std::array<WeightBeat*,4> &banks) {
    auto scatter=[&](unsigned base,unsigned end) {
        const size_t quarter=(end-base)*sizeof(Word)/4;
        const char *src=reinterpret_cast<const char*>(image+base);
        for (unsigned p=0; p<4; ++p)
            std::memcpy(banks[p]+base/8,src+p*quarter,quarter);
    };
    scatter(layout::HEAD,layout::FINAL_NORM);
    constexpr unsigned edges[]={layout::ATTN_Q,layout::ATTN_K,layout::ATTN_V,
        layout::ATTN_OUTPUT,layout::FFN_GATE,layout::FFN_UP,layout::FFN_DOWN,
        layout::LAYER_STRIDE};
    for (unsigned l=0; l<28; ++l) {
        unsigned base=layout::LAYERS+l*layout::LAYER_STRIDE;
        for (unsigned j=1; j<sizeof(edges)/sizeof(edges[0]); ++j)
            scatter(base+edges[j-1],base+edges[j]);
    }
}
