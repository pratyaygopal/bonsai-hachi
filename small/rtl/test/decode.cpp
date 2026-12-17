// AXI-Lite host and four ordered AXI4 memory slaves for the portable core.
// The memory window and register transactions mirror the board runner.
#include "Vbonsai_decode.h"
#include "decoder.h"
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <sys/mman.h>

namespace {
constexpr uint64_t base = 0x800000000ull;
constexpr size_t bytes = uint64_t(CountWord + 1) * 16;
struct Burst { uint64_t offset; unsigned left; };
struct Port {
    CData &arvalid, &arready, &arlen, &arsize, &arburst;
    QData &araddr;
    CData &rvalid, &rready, &rlast;
    VlWide<4> &rdata;
    CData &awvalid, &awready, &awlen, &awsize, &awburst;
    QData &awaddr;
    CData &wvalid, &wready, &wlast;
    SData &wstrb;
    VlWide<4> &wdata;
    CData &bvalid, &bready;
    std::deque<Burst> reads, writes;
    unsigned responses=0;
    bool single_burst=false;

    static Burst burst(uint64_t addr,unsigned len,unsigned size,unsigned type) {
        uint64_t count=uint64_t(len+1)*16;
        if (size!=4 || type!=1 || (addr&15) || addr<base || addr-base+count>bytes ||
            (addr&4095)+count>4096) throw std::runtime_error("AXI burst outside model aperture or 4 KiB page");
        return {addr-base,len+1};
    }
    void drive(uint8_t *mem) {
        arready=single_burst ? reads.empty() : reads.size()<8;
        awready=single_burst ? writes.empty() && !responses : writes.size()<4;
        rvalid=!reads.empty();
        rlast=rvalid && reads.front().left==1;
        if (rvalid) std::memcpy(rdata.data(),mem+reads.front().offset,16);
        wready=!writes.empty();
        bvalid=responses!=0;
    }
    void accept(uint8_t *mem) {
        if (rvalid && rready) {
            reads.front().offset+=16;
            if (!--reads.front().left) reads.pop_front();
        }
        if (bvalid && bready) --responses;
        if (wvalid && wready) {
            auto &w=writes.front();
            if (wlast!=(w.left==1) || w.offset<uint64_t(layout::KV)*16)
                throw std::runtime_error("AXI write length or immutable weights");
            for(unsigned i=0;i<16;++i)
                if(wstrb & (1u<<i)) mem[w.offset+i]=reinterpret_cast<uint8_t*>(wdata.data())[i];
            w.offset+=16;
            if (!--w.left) {writes.pop_front(); ++responses;}
        }
        if (arvalid && arready) reads.push_back(burst(araddr,arlen,arsize,arburst));
        if (awvalid && awready) writes.push_back(burst(awaddr,awlen,awsize,awburst));
    }
};
#define PORT(p) {p##_ARVALID,p##_ARREADY,p##_ARLEN,p##_ARSIZE,p##_ARBURST,p##_ARADDR, \
    p##_RVALID,p##_RREADY,p##_RLAST,p##_RDATA, p##_AWVALID,p##_AWREADY,p##_AWLEN, \
    p##_AWSIZE,p##_AWBURST,p##_AWADDR,p##_WVALID,p##_WREADY,p##_WLAST,p##_WSTRB,p##_WDATA, \
    p##_BVALID,p##_BREADY}
struct Simulation {
    Vbonsai_decode dut;
    Port ports[4]={PORT(dut.m_axi_ddr0),PORT(dut.m_axi_ddr1),PORT(dut.m_axi_ddr2),PORT(dut.m_axi_ddr3)};
    uint8_t *mem;
    uint64_t cycles=0;
    explicit Simulation(uint8_t *p):mem(p){}
    void low() {
        dut.ap_clk=0;
        for(auto &p:ports) p.drive(mem);
        dut.eval();
    }
    void rise() {
        for(auto &p:ports) p.accept(mem);
        dut.ap_clk=1; dut.eval();
        ++cycles;
        if (cycles%4000000==0) std::cerr<<"simulated "<<cycles<<" clocks\n";
        if (cycles>48000000) throw std::runtime_error("decoder timeout");
    }
    void tick() { low(); rise(); }
    void wait_done() {
        for (;;) {
            dut.s_axi_control_ARADDR=0; dut.s_axi_control_ARVALID=1;
            dut.s_axi_control_RREADY=1;
            unsigned status=0;
            bool received=false;
            while(!received) {
                low();
                bool ar=dut.s_axi_control_ARREADY && dut.s_axi_control_ARVALID;
                received=dut.s_axi_control_RVALID;
                status=dut.s_axi_control_RDATA;
                rise();
                if(ar)dut.s_axi_control_ARVALID=0;
            }
            if(status & 2)return;
            for(int i=0;i<256;++i)tick();
        }
    }
    void write(unsigned offset,unsigned value) {
        dut.s_axi_control_AWADDR=offset; dut.s_axi_control_AWVALID=1;
        dut.s_axi_control_WDATA=value; dut.s_axi_control_WSTRB=15; dut.s_axi_control_WVALID=1;
        dut.s_axi_control_BREADY=1;
        bool done=false;
        for(int i=0;i<100 && !done;++i) {
            low();
            bool aw=dut.s_axi_control_AWREADY && dut.s_axi_control_AWVALID;
            bool w=dut.s_axi_control_WREADY && dut.s_axi_control_WVALID;
            done=dut.s_axi_control_BVALID;
            rise();
            if(aw)dut.s_axi_control_AWVALID=0;
            if(w)dut.s_axi_control_WVALID=0;
        }
        if(!done)throw std::runtime_error("AXI-Lite write timed out");
    }
};
}

int main(int argc,char **argv) try {
    bool single=argc==3 && std::string(argv[2])=="--single";
    if(argc!=2 && !single)throw std::runtime_error("usage: decoder-sim weights.bin [--single]");
    auto *mem=static_cast<uint8_t*>(mmap(nullptr,bytes,PROT_READ|PROT_WRITE,MAP_ANONYMOUS|MAP_PRIVATE,-1,0));
    if(mem==MAP_FAILED)throw std::runtime_error("allocate simulation memory");
    std::ifstream image(argv[1],std::ios::binary|std::ios::ate);
    size_t weights=uint64_t(layout::KV)*16;
    if(image.tellg()!=static_cast<std::streamoff>(weights) || !image.seekg(0).read(reinterpret_cast<char*>(mem),weights))
        throw std::runtime_error("weight image size or read failure");
    auto word=[mem](unsigned i)->uint32_t& {return *reinterpret_cast<uint32_t*>(mem+uint64_t(i)*16);};
    Simulation sim(mem);
    for(auto &port:sim.ports) port.single_burst=single;
    sim.dut.ap_rst_n=0;
    for(int i=0;i<8;++i)sim.tick();
    sim.dut.ap_rst_n=1;
    for(int i=0;i<8;++i)sim.tick();
    for(unsigned offset:{0x10,0x1c,0x28,0x34}){sim.write(offset,0);sim.write(offset+4,8);}
    // Token IDs predicted by pinned llama.cpp for the one-ID prompt [16].
    // An out-of-range request acknowledges completion without touching output.
    word(OutputBase)=0xc0ffee;
    word(CountWord)=~0u;
    sim.write(0x40,Context); sim.write(0x48,1); sim.write(0x50,1); sim.write(0x00,1);
    sim.wait_done();
    if(word(CountWord)!=0 || word(OutputBase)!=0xc0ffee)throw std::runtime_error("context guard");
    word(layout::MAIL)=16;
    word(CountWord)=~0u;
    unsigned outputs=single ? 1 : 2;
    word(OutputBase+outputs)=0xc0ffee;
    sim.write(0x40,0);sim.write(0x48,1);sim.write(0x50,outputs);sim.write(0x00,1);
    sim.wait_done();
    if(word(CountWord)!=outputs || word(OutputBase)!=25 || (!single && word(OutputBase+1)!=16) || word(OutputBase+outputs)!=0xc0ffee){
        std::cerr<<"generated "<<word(OutputBase)<<" "<<word(OutputBase+1)<<"\n";
        throw std::runtime_error("decoder output mismatch");
    }
    std::cout<<"PASS full decoder, prompt [16], generated "<<(single ? "[25]" : "[25,16]")
             <<" in "<<sim.cycles<<" cycles\n";
    munmap(mem,bytes);
    return 0;
} catch(const std::exception &e) {std::cerr<<e.what()<<"\n";return 1;}
