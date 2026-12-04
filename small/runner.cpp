// The same token-level test runs the synthesizable function on a workstation
// or submits one autonomous generation command through UIO on the KV260.
#include "decoder.h"
#include "layout.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cerrno>
#include <fcntl.h>
#include <fstream>
#include <stdexcept>
#include <string>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>
using Clock=std::chrono::steady_clock;
constexpr size_t ImageBytes=size_t(layout::KV)*16;
static void check(bool ok,const char *s) { if(!ok) throw std::runtime_error(s); }
#ifdef BOARD
#include <glob.h>
static volatile uint32_t *regs;
static void connect_board() {
    glob_t paths={};
    check(glob("/sys/class/uio/uio*/name",0,nullptr,&paths)==0,"missing UIO");
    int fd=-1;
    for(size_t i=0;i<paths.gl_pathc;i++) {
        std::string path=paths.gl_pathv[i],name;
        std::getline(std::ifstream(path),name);
        if(name!="bonsai-small") continue;
        size_t pos=path.rfind("/uio");
        fd=open(("/dev"+path.substr(pos,path.size()-pos-5)).c_str(),O_RDWR|O_SYNC);
        break;
    }
    globfree(&paths);
    check(fd>=0 && flock(fd,LOCK_EX|LOCK_NB)==0,"load bonsai-small and release any existing session");
    regs=(volatile uint32_t*)mmap(nullptr,65536,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);
    check(regs!=MAP_FAILED,"UIO mmap");
    check((regs[0]&4)!=0,"decoder busy");
    const char *node="/proc/device-tree/reserved-memory/bitnet@800000000";
    unsigned char reg[16], expected[16]={0,0,0,8,0,0,0,0,0,0,0,0,128,0,0,0};
    std::ifstream f(std::string(node)+"/reg",std::ios::binary);
    check(f.read((char*)reg,16) && !memcmp(reg,expected,16) && !access((std::string(node)+"/no-map").c_str(),F_OK),"DDR reservation");
    for(unsigned addr:{0x10,0x1c,0x28,0x34}) { regs[addr/4]=0; regs[addr/4+1]=8; }
}
#endif
static unsigned load_uint(const Word *mem,unsigned idx) {
    return *(volatile const uint32_t*)(mem+idx);
}
static void store_uint(Word *mem,unsigned idx,unsigned value) {
    *(volatile uint32_t*)(mem+idx)=value;
}
static void run(Word *mem,unsigned start,unsigned prompt,unsigned n) {
#ifdef BOARD
    regs[0x40/4]=start;regs[0x48/4]=prompt;regs[0x50/4]=n;
    __sync_synchronize();regs[0]=1;
    auto until=Clock::now()+std::chrono::minutes(15);
    while(!(regs[0]&2)) { check(Clock::now()<until,"FPGA timeout"); usleep(100); }
    __sync_synchronize();
#else
    bonsai_decode(mem,mem,mem,mem,start,prompt,n);
#endif
}
int main(int argc,char **argv) try {
    if(argc<4) {fprintf(stderr,"usage: runner weights.bin output-count prompt-token-id...\n");return 2;}
    unsigned gen=std::stoul(argv[2]),prompt=argc-3;
    check(gen>=1 && prompt+gen-1<=Context,"context limit");
    std::vector<unsigned> ids;
    for(int i=3;i<argc;i++) {
        unsigned id=std::stoul(argv[i]);check(id<Vocab,"invalid token ID");ids.push_back(id);
    }
    int fd=open(argv[1],O_RDONLY); struct stat st;
    check(fd>=0 && fstat(fd,&st)==0 && size_t(st.st_size)==ImageBytes,"weight image size");
    size_t bytes=size_t(layout::MAIL+1024)*16;
#ifdef BOARD
    connect_board();
    int dev=open("/dev/mem",O_RDWR|O_SYNC);
    check(dev>=0,"/dev/mem");
    auto *mem=(Word*)mmap(nullptr,bytes,PROT_READ|PROT_WRITE,MAP_SHARED,dev,0x800000000ULL);
    check(mem!=MAP_FAILED,"DDR mmap");
    // The two Bonsai overlays and BitNet all invalidate this page before
    // replacing the DDR image. A changed boot or staged file forces a reload.
    auto *tag=(volatile uint32_t*)mmap(nullptr,4096,PROT_READ|PROT_WRITE,MAP_SHARED,dev,0x87ffff000ULL);
    check(tag!=MAP_FAILED,"identity mmap");
    std::string boot;
    std::getline(std::ifstream("/proc/sys/kernel/random/boot_id"),boot);
    check(boot.size()==36,"kernel boot id");
    std::array<uint32_t,16> identity={0x3142534b,1,(uint32_t)st.st_ino,(uint32_t)st.st_mtim.tv_sec,
                                     (uint32_t)st.st_mtim.tv_nsec,(uint32_t)ImageBytes};
    memcpy(identity.data()+6,boot.data(),boot.size());
    bool resident=std::equal(identity.begin(),identity.end(),tag);
    if(!resident) {tag[0]=0;__sync_synchronize();}
#else
    bool resident=false;
    auto *mem=(Word*)mmap(nullptr,bytes,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    check(mem!=MAP_FAILED,"simulation memory");
#endif
    std::vector<uint64_t> buf(65536);
    for(size_t off=0;!resident && off<ImageBytes;) {
        size_t n=std::min(ImageBytes-off,buf.size()*8);
        check(pread(fd,buf.data(),n,off)==(ssize_t)n,"short weight read");
        for(size_t i=0;i<n/8;i++) ((volatile uint64_t*)mem)[off/8+i]=buf[i];
        off+=n;
    }
    close(fd);
#ifdef BOARD
    if(!resident) {
        __sync_synchronize();
        for(size_t i=1;i<identity.size();i++) tag[i]=identity[i];
        __sync_synchronize();tag[0]=identity[0];__sync_synchronize();
    }
    fprintf(stderr,"weights=%s\n",resident?"resident":"loaded");
#endif
    for(unsigned i=0;i<prompt;i++) store_uint(mem,layout::MAIL+i,ids[i]);
    auto begin=Clock::now();
    run(mem,0,prompt,1);
    check(load_uint(mem,layout::MAIL+512)==1,"prefill failed");
    unsigned first=load_uint(mem,layout::MAIL+256);
    auto split=Clock::now();
    unsigned count=0;
    if(gen>1 && !end_of_generation(first)) {
        store_uint(mem,layout::MAIL,first);run(mem,prompt,1,gen-1);
        count=load_uint(mem,layout::MAIL+512);check(count>0 && count<gen,"decode failed");
    }
    auto end=Clock::now();
    printf("%u",first);
    for(unsigned i=0;i<count;i++) printf(" %u",load_uint(mem,layout::MAIL+256+i));
    puts("");fflush(stdout);
    double pre=std::chrono::duration<double>(split-begin).count();
    double dec=std::chrono::duration<double>(end-split).count();
    fprintf(stderr,"prompt=%u prefill_s=%.6f decode_steps=%u decode_s=%.6f decode_tok_s=%.4f\n",
            prompt,pre,count,dec,count/dec);
    return 0;
} catch(const std::exception &e) {fprintf(stderr,"%s\n",e.what());return 1;}
