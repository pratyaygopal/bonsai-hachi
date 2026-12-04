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
static void set(Word &w,unsigned f,float x) {
    uint32_t b;memcpy(&b,&x,4);
    w.range(32*f+31,32*f)=b;
}
static float get(Word w,unsigned f) {
    uint32_t b=(uint32_t)(w>>(32*f));float x;memcpy(&x,&b,4);return x;
}
int main() {
    const unsigned io=Context*512;
    std::vector<Word> mem(133120);
    for(unsigned pos:{0u,31u,34u,Context-1}) {
        for(unsigned h=0;h<16;h++) for(unsigned j=0;j<128;j++)
            set(mem[io+h*32+j/4],j%4,val(pos,h,j,1));
        for(unsigned h=0;h<8;h++) for(unsigned j=0;j<128;j++) {
            set(mem[io+512+h*32+j/4],j%4,val(pos,h,j,2));
            set(mem[io+768+h*32+j/4],j%4,val(pos,h,j,3));
            for(unsigned t=0;t<pos;t++) {
                unsigned a=h*Context*64+t*64+j/4;
                set(mem[a],j%4,val(t,h,j,2));
                set(mem[a+32],j%4,val(t,h,j,3));
            }
        }
        test_attention(mem.data(),pos);
        double worst=0.;
        for(unsigned h=0;h<16;h++) {
            double prob[Context],den=0.;
            for(unsigned t=0;t<=pos;t++) {
                double dot=0.;
                for(unsigned j=0;j<128;j++) dot+=val(pos,h,j,1)*val(t,h/2,j,2);
                prob[t]=std::exp(dot/std::sqrt(128.));den+=prob[t];
            }
            for(unsigned j=0;j<128;j++) {
                double ref=0.;
                for(unsigned t=0;t<=pos;t++) ref+=prob[t]*val(t,h/2,j,3);
                double err=std::abs(ref/den-get(mem[io+1024+h*32+j/4],j%4));
                if(!std::isfinite(err) || err>2e-5) return 1;
                worst=std::max(err,worst);
            }
        }
        printf("position %u: all 2,048 outputs match; maximum error %.9g\n",pos,worst);
    }
}
