// XSim DPI backing for five independent AXI address spaces.
#include "../pack.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <sys/mman.h>
#include <vector>

namespace {
Word *state;
std::array<std::vector<WeightBeat>,4> banks;
constexpr size_t StateBytes=(size_t(CountWord)+1)*16;
constexpr uint64_t bases[]={0,0x80000000,0xc0000000,0x100000000,0x140000000};
void fail(const char *msg) { std::fprintf(stderr,"%s\n",msg); std::abort(); }
}

extern "C" void init_memory(const char *path,int outputs) {
    state=static_cast<Word*>(mmap(nullptr,StateBytes,PROT_READ|PROT_WRITE,MAP_ANONYMOUS|MAP_PRIVATE,-1,0));
    auto *f=std::fopen(path,"rb");
    if(state==MAP_FAILED || !f || std::fread(state,16,layout::KV,f)!=layout::KV || std::fgetc(f)!=EOF)
        fail("invalid weights or state allocation");
    std::fclose(f);
    std::array<WeightBeat*,4> ptrs;
    for(unsigned p=0;p<4;++p) {
        banks[p].resize(BankBytes/32);
        ptrs[p]=banks[p].data();
    }
    split_weights(state,ptrs);
    state[layout::MAIL]=16;
    state[CountWord]=~Word(0);
    state[OutputBase+outputs]=0xc0ffee;
}

extern "C" void read_beat(int port,unsigned long long addr,unsigned *data) {
    size_t width=port ? 32 : 16;
    auto off=addr-bases[port];
    size_t capacity=port ? BankBytes : StateBytes;
    if(addr<bases[port] || off>capacity-width || off%width) fail("AXI read outside assigned bank");
    auto *buf=port ? reinterpret_cast<const char*>(banks[port-1].data()) : reinterpret_cast<const char*>(state);
    std::memset(data,0,32);
    std::memcpy(data,buf+off,width);
}

extern "C" void write_state(unsigned long long addr,const unsigned *data,unsigned mask) {
    if(addr%16 || addr<layout::KV*16ull || addr>StateBytes-16) fail("illegal state write");
    for(unsigned i=0;i<16;++i)
        if(mask & (1u<<i)) reinterpret_cast<char*>(state)[addr+i]=reinterpret_cast<const char*>(data)[i];
}

extern "C" int check_output(int outputs) {
    std::printf("output=%u",unsigned(state[OutputBase]));
    if(outputs==2) std::printf(",%u",unsigned(state[OutputBase+1]));
    std::printf(" count=%u\n",unsigned(state[CountWord]));
    return state[CountWord]==unsigned(outputs) && state[OutputBase]==25 &&
           (outputs==1 || state[OutputBase+1]==16) && state[OutputBase+outputs]==0xc0ffee;
}
