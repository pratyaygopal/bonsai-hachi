#include "../decoder.h"
#include "layout.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
extern "C" void test_projection(Word*,Word*,Word*,Word*,unsigned);
int main() {
    FILE *raw=fopen(getenv("SMALL_GGUF"),"rb"),*image=fopen(getenv("SMALL_IMAGE"),"rb");
    if(!raw || !image) return 2;
    struct Fixture {unsigned width,offset,layout;};
    for(auto c:{Fixture{2048,95092992,layout::ATTN_Q},Fixture{6144,96862976,layout::FFN_DOWN}}) {
        std::vector<Word> banks[4];
        unsigned groups=c.width/64, bankrows=512;
        std::vector<unsigned char> tile(32*groups*18);
        std::vector<float> ref;
        for(unsigned p=0;p<4;p++) {
            banks[p].resize(16384);
            fseek(image,(layout::LAYERS+c.layout)*16L+p*bankrows*groups*18L,SEEK_SET);
            if(fread(tile.data(),1,tile.size(),image)!=tile.size()) return 2;
            for(unsigned j=0;j<tile.size()/16;j++) for(unsigned k=0;k<16;k++)
                banks[p][p*(tile.size()/16)+j] |= Word(tile[j*16+k])<<(8*k);
            fseek(raw,c.offset+p*bankrows*groups*18L,SEEK_SET);
            if(fread(tile.data(),1,tile.size(),raw)!=tile.size()) return 2;
            for(unsigned r=0;r<32;r++) {
                double sum=0;
                for(unsigned g=0;g<groups;g++) {
                    const auto *b=&tile[(r*groups+g)*18];
                    unsigned h=b[0]+256*b[1],e=(h>>10)&31;
                    double scale=std::ldexp(double((e?1024:0)+(h&1023)),e?int(e)-25:-24);
                    if(h&32768) scale=-scale;
                    int dot=0;
                    for(unsigned j=0;j<64;j++) {
                        unsigned i=g*64+j;
                        int x=i%32==0 ? 127 : (int)((i*31+13)%255)-127;
                        dot+=x*(int((b[2+j/4]>>(2*(j%4)))&3)-1);
                    }
                    sum+=dot*scale;
                }
                ref.push_back(sum);
            }
        }
        test_projection(banks[0].data(),banks[1].data(),banks[2].data(),banks[3].data(),c.width);
        unsigned best=0;
        for(unsigned i=0;i<128;i++) {
            uint32_t b=(uint32_t)banks[0][4097+i];float y;memcpy(&y,&b,4);
            if(!std::isfinite(y)||std::abs(y-ref[i])>2.e-5f*(1+std::abs(ref[i]))) {
                fprintf(stderr,"width %u row %u got %.9g expected %.9g\n",c.width,i,y,ref[i]);return 1;
            }
            if(ref[i]>ref[best]) best=i;
        }
        if((unsigned)banks[0][4096]!=best) return 1;
        printf("width %u: 128 rows and winner match GGUF\n",c.width);
    }
    fclose(raw);fclose(image);
}
