#pragma once
#include "../decoder.h"
#if defined(__SYNTHESIS__) || defined(BONSAI_RTL_TYPE)
using WeightBeat = ap_uint<256>;
static Word beat_word(WeightBeat beat, unsigned half) {
    return Word(beat >> (half * 128));
}
#else
struct WeightBeat { Word halves[2]; };
static Word beat_word(WeightBeat beat, unsigned half) { return beat.halves[half]; }
#endif

extern "C" void bonsai_hbm(Word *state, const WeightBeat *p0, const WeightBeat *p1,
                           const WeightBeat *p2, const WeightBeat *p3,
                           unsigned start, unsigned prompt, unsigned generate);
