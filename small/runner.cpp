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
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>
#ifdef BONSAI_U55C
#include "u55c/transport.h"
#include <memory>
static std::unique_ptr<HbmDecoder> hbm;
#endif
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
        if(name!="bonsai-32k") continue;
        size_t pos=path.rfind("/uio");
        fd=open(("/dev"+path.substr(pos,path.size()-pos-5)).c_str(),O_RDWR|O_SYNC);
        break;
    }
    globfree(&paths);
    check(fd>=0 && flock(fd,LOCK_EX|LOCK_NB)==0,"load bonsai-32k and release any existing session");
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
static void emit_available(const Word *mem,unsigned n,unsigned &sent) {
    while(sent<n) {
        unsigned id=load_uint(mem,OutputBase+sent);
        if(id>=Vocab) break;
        printf("TOKEN %u\n",id);++sent;
        fflush(stdout);
    }
}
static void run(Word *mem,unsigned start,unsigned prompt,unsigned n,bool stream=false) {
    unsigned sent=0;
    if(stream) for(unsigned i=0;i<n;i++) store_uint(mem,OutputBase+i,0xffffffffu);
#ifdef BOARD
    regs[0x40/4]=start;regs[0x48/4]=prompt;regs[0x50/4]=n;
    __sync_synchronize();regs[0]=1;
    // A late-context token scans the entire historical KV. Scale the watchdog
    // with both token count and worst-case history for this command.
    uint64_t steps=uint64_t(prompt)+n-1;
    auto until=Clock::now()+std::chrono::seconds(60+steps*(2+(start+steps)/128));
    while(!(regs[0]&2)) {
        if(stream) emit_available(mem,n,sent);
        check(Clock::now()<until,"FPGA timeout"); usleep(100);
    }
    __sync_synchronize();
#elif defined(BONSAI_U55C)
    hbm->run(mem,start,prompt,n);
#else
    bonsai_decode(mem,mem,mem,mem,start,prompt,n);
#endif
    if(stream) emit_available(mem,n,sent);
}
static void generate(Word *mem,const std::vector<unsigned> &ids,unsigned gen,bool stream,bool report_timing=false,
                     std::vector<unsigned> *cached_prefix=nullptr) {
    unsigned prompt=ids.size();
    auto begin=Clock::now();
    unsigned first=0;
    unsigned processed=0;
    // Only completed positions have KV. Process at least the final prompt ID to get logits.
    while(cached_prefix && processed<cached_prefix->size() && processed+1<prompt &&
          ids[processed]==(*cached_prefix)[processed]) ++processed;
    for(unsigned start=processed;start<prompt;) {
        unsigned chunk=std::min({128u,prompt-start,std::max(1u,32768u/(start+1))});
        for(unsigned i=0;i<chunk;i++) store_uint(mem,layout::MAIL+i,ids[start+i]);
        run(mem,start,chunk,1,stream && start+chunk==prompt);
        check(load_uint(mem,CountWord)==1,"prefill failed");
        first=load_uint(mem,OutputBase);
        check(first<Vocab,"invalid prefill result");
        start+=chunk;
        if(stream && start<prompt) fprintf(stderr,"prefill %u/%u\n",start,prompt);
    }
    auto split=Clock::now();
    std::vector<unsigned> output={first};
    while(output.size()<gen && !end_of_generation(output.back())) {
        unsigned start=prompt+output.size()-1;
        // Keep each command autonomous and bound the work remaining if the
        // client disconnects. At long context each individual token costs more.
        unsigned chunk=std::min({32u,unsigned(gen-output.size()),std::max(1u,8192u/(start+1))});
#ifdef BONSAI_XRT
        if(stream) chunk=1;
#endif
        store_uint(mem,layout::MAIL,output.back());
        run(mem,start,1,chunk,stream);
        unsigned count=load_uint(mem,CountWord);check(count>0 && count<=chunk,"decode failed");
        for(unsigned i=0;i<count;i++) {
            unsigned id=load_uint(mem,OutputBase+i);check(id<Vocab,"invalid generated token");
            output.push_back(id);
        }
    }
    auto end=Clock::now();
    if(!stream) {
        for(size_t i=0;i<output.size();i++) printf(i?" %u":"%u",output[i]);
        puts("");fflush(stdout);
    }
    unsigned count=output.size()-1;
    double pre=std::chrono::duration<double>(split-begin).count();
    double dec=std::chrono::duration<double>(end-split).count();
    if(cached_prefix) {
        *cached_prefix=ids;
        cached_prefix->insert(cached_prefix->end(),output.begin(),output.end()-1);
    }
    if(report_timing) printf("TIMING %.9f %.9f\n",pre,dec);
    else if(!stream) fprintf(stderr,"prompt=%u prefill_s=%.6f decode_steps=%u decode_s=%.6f decode_tok_s=%.4f\n",
            prompt,pre,count,dec,count/dec);
}
int main(int argc,char **argv) try {
#ifdef BONSAI_XRT
    if(argc<4) throw std::runtime_error("usage: xrt-runner image.xclbin [--stream] weights.bin output-count prompt-id...");
    const char *xclbin=argv[1];
    --argc; ++argv;
#endif
    bool report_timing=argc>1 && std::string(argv[1])=="--session-stats";
    bool session=report_timing || (argc>1 && std::string(argv[1])=="--session");
    if(session) {--argc;++argv;}
    bool stream=argc>1 && std::string(argv[1])=="--stream";
    if(stream) {--argc;++argv;}
    std::vector<unsigned> ids;
    unsigned gen=0;
    if (session) {
        check(argc==2, "usage: --session [--stream] weights.bin");
    } else {
        if(argc<4) {fprintf(stderr,"usage: runner weights.bin output-count prompt-token-id...\n");return 2;}
        unsigned long requested=std::stoul(argv[2]);
        check(requested>=1 && requested<=Context,"invalid output count");
        gen=requested;
        if(argc==4 && std::string(argv[3])=="--stdin") {
            unsigned long id;
            while(std::cin>>id) {
                check(id<Vocab && ids.size()<Context,"invalid token ID or prompt length");
                ids.push_back(id);
            }
            check(std::cin.eof(),"invalid input");
        } else for(int i=3;i<argc;i++) {
            unsigned long id=std::stoul(argv[i]);check(id<Vocab,"invalid token ID");ids.push_back(id);
        }
        check(!ids.empty() && ids.size()<=Context && gen-1<=Context-ids.size(),"context limit");
    }
    int fd=open(argv[1],O_RDONLY); struct stat st;
    check(fd>=0 && fstat(fd,&st)==0 && size_t(st.st_size)==ImageBytes,"weight image size");
    size_t bytes=size_t(CountWord+1)*16;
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
#ifdef BONSAI_XRT
    const char *device=std::getenv("BONSAI_XRT_DEVICE");
    hbm=std::make_unique<HbmDecoder>(device ? device : "0",xclbin);
    auto *mem=hbm->state_mapping();
#else
    auto *mem=(Word*)mmap(nullptr,bytes,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    check(mem!=MAP_FAILED,"simulation memory");
#endif
#endif
    std::vector<uint64_t> buf(65536);
    for(size_t off=0;!resident && off<ImageBytes;) {
        size_t n=std::min(ImageBytes-off,buf.size()*8);
        check(pread(fd,buf.data(),n,off)==(ssize_t)n,"short weight read");
        for(size_t i=0;i<n/8;i++) ((volatile uint64_t*)mem)[off/8+i]=buf[i];
        off+=n;
    }
    close(fd);
#ifdef BONSAI_U55C
#ifndef BONSAI_XRT
    hbm=std::make_unique<HbmDecoder>();
#endif
    hbm->load(mem);
#endif
#ifdef BOARD
    if(!resident) {
        __sync_synchronize();
        for(size_t i=1;i<identity.size();i++) tag[i]=identity[i];
        __sync_synchronize();tag[0]=identity[0];__sync_synchronize();
    }
    if(!stream) fprintf(stderr,"weights=%s\n",resident?"resident":"loaded");
#endif
#ifdef BONSAI_TEST_FINAL_POSITION
    // The rest of the DDR aperture contains a synthetic zero-valued history.
    // Keep the identity page and weights intact. Exercise the real top-level
    // interface and check that output canaries survive a full history read.
    check(ids.size()==1 && gen==1,"boundary fixture takes one token");
    for(size_t i=size_t(layout::KV)*2;i<size_t(layout::MAIL)*2;i++)
        ((volatile uint64_t*)mem)[i]=0;
    store_uint(mem,layout::MAIL,ids[0]);
    store_uint(mem,OutputBase+1,0xc0ffee);
    auto begin_boundary=Clock::now();
    run(mem,Context-1,1,1);
    check(load_uint(mem,CountWord)==1 && load_uint(mem,OutputBase+1)==0xc0ffee,"final-position mailbox");
    unsigned last=load_uint(mem,OutputBase);
    check(last<Vocab,"final-position output");
    double zero_seconds=std::chrono::duration<double>(Clock::now()-begin_boundary).count();
    // Plant a high-amplitude value in the penultimate position of every KV
    // head. With zero keys it still influences the softmax across 32K entries.
    // Independent packing makes truncation of the high address observable.
    for(unsigned layer=0;layer<28;layer++) for(unsigned h=0;h<8;h++) {
        uint64_t record[26]={};
        record[1]=0x4500450045004500ULL; // Four BF16 value scales of 2048.
        for(unsigned j=0;j<128;j++) {
            unsigned group=4+j/32,i=j%32;
            unsigned code=((j*37+h*17+layer*11)%19)<9 ? 1 : 63;
            record[2*(1+group)+i/16] |= uint64_t(code&15)<<(4*(i%16));
            record[18+group] |= uint64_t(code>>4)<<(2*i);
        }
        unsigned addr=layout::KV+(8*layer+h)*HeadWords+kv_words(Context-2);
        for(unsigned i=0;i<26;i++) ((volatile uint64_t*)(mem+addr))[i]=record[i];
    }
    auto seeded_begin=Clock::now();
    run(mem,Context-1,1,1);
    unsigned seeded=load_uint(mem,OutputBase);
    check(load_uint(mem,CountWord)==1 && seeded<Vocab && seeded!=last,"high KV record had no effect");
    double seeded_seconds=std::chrono::duration<double>(Clock::now()-seeded_begin).count();
    run(mem,Context,1,1);
    check(load_uint(mem,CountWord)==0 && load_uint(mem,OutputBase+1)==0xc0ffee,"past-end guard");
    printf("position=%u zero_id=%u seeded_id=%u zero_s=%.3f seeded_s=%.3f past_end=rejected\n",
           Context-1,last,seeded,zero_seconds,seeded_seconds);
    return 0;
#endif
    if (session) {
        std::vector<unsigned> cached_prefix;
        puts("READY"); fflush(stdout);
        for (std::string line; std::getline(std::cin,line);) {
            if(report_timing && line=="RESET") {
                cached_prefix.clear(); puts("CLEARED"); fflush(stdout); continue;
            }
            std::istringstream request(line);
            unsigned limit, id;
            check(bool(request >> limit) && limit >= 1 && limit <= Context, "invalid output limit");
            ids.clear();
            while (!(request >> std::ws).eof()) {
                check(bool(request >> id) && id < Vocab && ids.size() < Context,
                      "invalid token ID or prompt length");
                ids.push_back(id);
            }
            check(request.eof() && !ids.empty() && limit - 1 <= Context - ids.size(), "invalid request");
            generate(mem,ids,limit,stream,report_timing,report_timing && stream ? &cached_prefix : nullptr);
            puts("DONE"); fflush(stdout);
        }
    } else {
        generate(mem,ids,gen,stream);
    }
    return 0;
} catch(const std::exception &e) {
#ifdef BONSAI_XRT
    report_bonsai_xrt_error(e);
#else
    fprintf(stderr,"%s\n",e.what());
#endif
    return 1;
}
