#include "../decoder.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>
extern "C" void test_attention(Word*,unsigned);
static float val(unsigned t,unsigned h,unsigned j,unsigned salt) {
    return (int((t*71+h*97+j*37+j*t*7+salt*11)%251)-125)/128.f;
}
static unsigned scale_for(unsigned t,unsigned h,unsigned group,unsigned salt) {
    float peak=0;
    for(unsigned j=0;j<32;j++) peak=std::max(peak,std::abs(val(t,h,group*32+j,salt)));
    float scale=peak/31.f;
    uint32_t b;memcpy(&b,&scale,4);
    return (b+32767+((b>>16)&1))>>16;
}
static float expand(unsigned b) {
    uint32_t bits=b<<16;
    float x;memcpy(&x,&bits,4);return x;
}
static int level(unsigned t,unsigned h,unsigned j,unsigned salt,unsigned scale) {
    return std::clamp((int)std::lround(val(t,h,j,salt)/expand(scale)),-31,31);
}
static float cached(unsigned t,unsigned h,unsigned j,unsigned salt) {
    if(t<ExactPrefix) return val(t,h,j,salt);
    unsigned scale=scale_for(t,h,j/32,salt);
    return expand(scale)*level(t,h,j,salt,scale);
}
static void set(Word &w,unsigned f,float x) {
    uint32_t b;memcpy(&b,&x,4);
    w.range(32*f+31,32*f)=b;
}
static float get(Word w,unsigned f) {
    uint32_t b=(uint32_t)(w>>(32*f));float x;memcpy(&x,&b,4);return x;
}
int main() {
    const unsigned stride=kv_words(516),io=stride*8;
    std::vector<Word> mem(266240);
    for(unsigned pos:{0u,34u,512u,515u}) {
        for(unsigned h=0;h<16;h++) for(unsigned j=0;j<128;j++)
            set(mem[io+h*32+j/4],j%4,val(pos,h,j,1));
        for(unsigned h=0;h<8;h++) for(unsigned j=0;j<128;j++) {
            set(mem[io+512+h*32+j/4],j%4,val(pos,h,j,2));
            set(mem[io+768+h*32+j/4],j%4,val(pos,h,j,3));
            for(unsigned t=0;t<pos && t<ExactPrefix;t++) {
                unsigned a=h*stride+t*64+j/4;
                set(mem[a],j%4,val(t,h,j,2));
                set(mem[a+32],j%4,val(t,h,j,3));
            }
        }
        // Historical Q6 records use an independent bit-level encoder.
        for(unsigned t=ExactPrefix;t<pos;t++) for(unsigned h=0;h<8;h++) {
            unsigned base=h*stride+kv_words(t);
            for(unsigned i=0;i<13;i++) mem[base+i]=0;
            for(unsigned g=0;g<8;g++) {
                unsigned salt=g<4 ? 2 : 3;
                unsigned scale=scale_for(t,h,g%4,salt);
                mem[base].range(g*16+15,g*16)=scale;
                for(unsigned j=0;j<32;j++) {
                    int u=level(t,h,(g%4)*32+j,salt,scale)+32;
                    mem[base+1+g].range(4*j+3,4*j)=u&15;
                    unsigned bit=(g%2)*64+j*2;
                    mem[base+9+g/2].range(bit+1,bit)=u>>4;
                }
            }
        }
        test_attention(mem.data(),pos);
        double worst=0.;
        for(unsigned h=0;h<16;h++) {
            double prob[516],den=0.;
            for(unsigned t=0;t<=pos;t++) {
                double dot=0.;
                for(unsigned j=0;j<128;j++) dot+=val(pos,h,j,1)*cached(t,h/2,j,2);
                prob[t]=std::exp(dot/std::sqrt(128.));den+=prob[t];
            }
            for(unsigned j=0;j<128;j++) {
                double ref=0.;
                for(unsigned t=0;t<=pos;t++) ref+=prob[t]*cached(t,h/2,j,3);
                double err=std::abs(ref/den-get(mem[io+1024+h*32+j/4],j%4));
                if(!std::isfinite(err) || err>2e-5) return 1;
                worst=std::max(err,worst);
            }
        }
        printf("position %u: all 2,048 outputs match; maximum error %.9g\n",pos,worst);
    }
}
