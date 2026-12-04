// A cheap deterministic stand-in for the neural network to exercise every
// host input/output position and command boundary in a single regression.
#include "../decoder.h"
#include <cstdlib>

extern "C" void bonsai_decode(Word *mem, Word *, Word *, Word *,
                             unsigned start, unsigned prompt, unsigned generate) {
    static unsigned expected_start=0;
    if(start!=expected_start || !prompt || !generate ||
       start+prompt+generate-1>Context) std::abort();
    unsigned count=0,next=0;
    for(unsigned i=0;i<prompt+generate-1;i++) {
        unsigned token=i<prompt ? unsigned(mem[layout::MAIL+i]) : next;
        if(token!=(start+i+1)%127) std::abort();
        next=(token+1)%127;
        if(i+1>=prompt) mem[OutputBase+count++]=next;
    }
    expected_start=start+prompt+generate-1;
    mem[CountWord]=count;
}
