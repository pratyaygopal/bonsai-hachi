#include "decoder.h"
#include "layout.h"
#include <cmath>
#include <cstdint>
#if !defined(__SYNTHESIS__) && !defined(BONSAI_RTL_TYPE) && defined(__AVX2__) && defined(__BMI2__)
#include <immintrin.h>
#define HOST_DOT_AVX2 1
#endif
#if defined(__SYNTHESIS__) || defined(BONSAI_RTL_TYPE)
#include <hls_half.h>
#include <hls_stream.h>
#endif

static float fp32(uint32_t u) {
    union { float f; uint32_t u; } b; b.u=u; return b.f;
}
static uint32_t bits(float f) {
    union { float f; uint32_t u; } b; b.f=f; return b.u;
}
static float half_value(uint16_t h) {
#pragma HLS inline
    unsigned e=(h>>10)&31, m=h&1023;
    if (!e) return (h&32768 ? -(float)m : (float)m)*0x1p-24f;
    return fp32((uint32_t(h&32768)<<16) | ((e+112)<<23) | (m<<13));
}
static float round_half(float f) {
#if defined(__SYNTHESIS__) || defined(BONSAI_RTL_TYPE)
    return (float)(half)f;
#else
    return (float)(_Float16)f;
#endif
}
struct Act {
    uint64_t octet[8];
    float scale[2];
};
struct Winner { float score; unsigned row; };
static void quantize(const float *x, unsigned groups, Act a[4][96]) {
#pragma HLS array_partition variable=a complete dim=1
    for (unsigned g=0;g<groups;g++) {
        Act v;
        for(unsigned h=0;h<2;h++) {
            float mx=0;
            for(unsigned j=0;j<32;j++) {
#pragma HLS pipeline II=1
                float z=std::fabs(x[64*g+32*h+j]);
                if(z>mx) mx=z;
            }
            float d=mx/127.f, inv=mx ? 127.f/mx : 0.f;
            v.scale[h]=round_half(d);
            for(unsigned b=0;b<4;b++) {
                uint64_t octet=0;
                for(unsigned k=0;k<8;k++) {
#pragma HLS pipeline II=1
                    float z=x[64*g+32*h+8*b+k]*inv;
                    int q=(int)z;
                    float fraction=std::fabs(z-q);
                    if(fraction>.5f || (fraction==.5f && (q&1))) q+=z>0 ? 1 : -1;
                    octet |= uint64_t(uint8_t(q)) << (8*k);
                }
                v.octet[4*h+b]=octet;
            }
        }
        for(unsigned p=0;p<4;p++) {
#pragma HLS unroll
            a[p][g]=v;
        }
    }
}
static int dot_half(uint64_t codes, const uint64_t *a) {
#pragma HLS inline
#if HOST_DOT_AVX2
    const uint64_t mask=0x0303030303030303ULL;
    __m256i weights=_mm256_set_epi64x(_pdep_u64(codes>>48,mask),_pdep_u64(codes>>32,mask),
                                      _pdep_u64(codes>>16,mask),_pdep_u64(codes,mask));
    __m256i ones=_mm256_set1_epi8(1);
    __m256i vals=_mm256_sign_epi8(_mm256_loadu_si256((const __m256i*)a),_mm256_sub_epi8(weights,ones));
    __m256i sums=_mm256_madd_epi16(_mm256_maddubs_epi16(ones,vals),_mm256_set1_epi16(1));
    __m128i four=_mm_add_epi32(_mm256_castsi256_si128(sums),_mm256_extracti128_si256(sums,1));
    four=_mm_hadd_epi32(four,four);
    return _mm_cvtsi128_si32(_mm_hadd_epi32(four,four));
#else
    int sum=0;
    for(unsigned k=0;k<32;k++) {
#pragma HLS unroll
        int x=(int8_t)(a[k/8]>>(8*(k%8)));
        unsigned q=(codes>>(2*k))&3;
        sum += q==0 ? -x : q==1 ? 0 : x;
    }
    return sum;
#endif
}
#if defined(__SYNTHESIS__) || defined(BONSAI_RTL_TYPE)
using Stream=hls::stream<Word>;
static void burst(const Word *mem, unsigned n, Stream &s) {
    for(unsigned i=0;i<n;i++) {
#pragma HLS pipeline II=1
        s.write(mem[i]);
    }
}
#else
struct Stream {
    const Word *p;
    Word read() { return *p++; }
};
#endif
static void reduce_tiles(Stream &s, const Act a[96], unsigned groups, unsigned rows,
                         unsigned valid, bool head, float y[1536], Winner &best) {
    // Keep the floating-point pipeline full across group and tile boundaries.
    // A lane is revisited every 18 cycles, beyond the FP accumulation latency.
    float sum[16];
#pragma HLS array_partition variable=sum complete
    Word scales[2];
#pragma HLS array_partition variable=scales complete
    unsigned lane=0,g=0,row=0,best_key=0,best_row=0;
    unsigned words=rows/16*groups*18;
    for(unsigned i=0;i<words;i++) {
#pragma HLS pipeline II=1
#pragma HLS dependence variable=sum inter false
        Word w=s.read();
        if(lane<2) scales[lane]=w;
        else {
            unsigned j=lane-2;
            Act act=a[g];
#pragma HLS array_partition variable=act.octet complete
            int lo=dot_half((uint64_t)w,act.octet);
            int hi=dot_half((uint64_t)(w>>64),act.octet+4);
            float d=half_value((uint16_t)(scales[j/8]>>(16*(j%8))));
            float value=(g ? sum[j] : 0.f)+d*(act.scale[0]*lo+act.scale[1]*hi);
            sum[j]=value;
            if(g+1==groups) {
                if(!head) y[row+j]=value;
                unsigned b=bits(value),key=b^((b>>31)?0xffffffffu:0x80000000u);
                if(row+j<valid && key>best_key) {best_key=key;best_row=row+j;}
            }
        }
        if(++lane==18) {
            lane=0;
            if(++g==groups) {g=0;row+=16;}
        }
    }
    best.score=fp32(best_key ^ ((best_key>>31)?0x80000000u:0xffffffffu));
    best.row=best_row;
}
template<int Port> static void stripe(const Word *mem, unsigned base, const Act a[96],
                                      unsigned groups,unsigned rows,unsigned valid,bool head,
                                      float y[1536],Winner &winner) {
#pragma HLS inline off
    unsigned n=(rows/16)*groups*18;
#if defined(__SYNTHESIS__) || defined(BONSAI_RTL_TYPE)
#pragma HLS dataflow
    Stream s;
#pragma HLS stream variable=s depth=256
    burst(mem+base,n,s);
#else
    Stream s={mem+base};
#endif
    reduce_tiles(s,a,groups,rows,valid,head,y,winner);
}
static void parallel(Word *p0,Word *p1,Word *p2,Word *p3,unsigned base,
                     Act a[4][96],unsigned groups,unsigned rows,unsigned actual,bool head,
                     float out[4][1536],Winner wins[4]) {
#pragma HLS inline off
#pragma HLS dataflow
#pragma HLS array_partition variable=a complete dim=1
#pragma HLS array_partition variable=out complete dim=1
#pragma HLS array_partition variable=wins complete
    unsigned stride=(rows/16)*groups*18;
    stripe<0>(p0,base,a[0],groups,rows,rows,head,out[0],wins[0]);
    stripe<1>(p1,base+stride,a[1],groups,rows,rows,head,out[1],wins[1]);
    stripe<2>(p2,base+2*stride,a[2],groups,rows,rows,head,out[2],wins[2]);
    stripe<3>(p3,base+3*stride,a[3],groups,rows,actual-3*rows,head,out[3],wins[3]);
}

static unsigned project(Word *p0,Word *p1,Word *p2,Word *p3,unsigned base,
                        Act a[4][96],unsigned width,unsigned rows,float *y,bool head=false) {
#pragma HLS inline off
    static float out[4][1536];
#pragma HLS array_partition variable=out complete dim=1
    Winner wins[4];
#pragma HLS array_partition variable=wins complete
    unsigned per=((rows+63)/64)*16;
    parallel(p0,p1,p2,p3,base,a,width/64,per,rows,head,out,wins);
    if(!head) {
        for(unsigned p=0;p<4;p++)
            for(unsigned i=0;i<per;i++) {
#pragma HLS pipeline II=1
                y[p*per+i]=out[p][i];
            }
    }
    unsigned best=0;
    for(unsigned p=1;p<4;p++) if(wins[p].score>wins[best].score) best=p;
    return best*per+wins[best].row;
}
static void read_floats(const Word *mem,unsigned base,float *y,unsigned n) {
    for(unsigned i=0;i<n/4;i++) {
#pragma HLS pipeline
        Word w=mem[base+i];
        for(unsigned j=0;j<4;j++) y[4*i+j]=fp32((uint32_t)(w>>(32*j)));
    }
}
static void write_floats(Word *mem,unsigned base,const float *y,unsigned n) {
    for(unsigned i=0;i<n/4;i++) {
#pragma HLS pipeline
        Word w=0;
        for(unsigned j=0;j<4;j++) w |= Word(bits(y[4*i+j]))<<(32*j);
        mem[base+i]=w;
    }
}
static void norm(const Word *mem,unsigned base,const float *x,float *y,unsigned n) {
    float scale[2048]; double sum[16]={};
#pragma HLS array_partition variable=sum complete
    read_floats(mem,base,scale,n);
    for(unsigned i=0;i<n;i++) {
#pragma HLS pipeline II=1
        sum[i%16]+=x[i]*x[i];
    }
    double total=0;
    for(unsigned i=0;i<16;i++) total+=sum[i];
    float inv=1.f/std::sqrt((float)(total/n)+1.e-6f);
    for(unsigned i=0;i<n;i++) {
#pragma HLS pipeline II=1
        y[i]=x[i]*inv*scale[i];
    }
}
static void rotate(Word *mem,unsigned norm_base,float *vec,unsigned heads,const float rope[128]) {
    for(unsigned h=0;h<heads;h++) {
        float b[128];
        norm(mem,norm_base,vec+h*128,b,128);
        for(unsigned j=0;j<64;j++) {
#pragma HLS pipeline II=1
            float c=rope[2*j],s=rope[2*j+1],x=b[j],y=b[j+64];
            vec[h*128+j]=round_half(x*c-y*s);
            vec[h*128+j+64]=round_half(x*s+y*c);
        }
    }
}
static void attend(Word *mem,unsigned layer,unsigned pos,float q[2048],
                   const float k[1024],const float v[1024],float out[2048]) {
    // Group the two query heads sharing each KV head. All historical K/V
    // words for a head are contiguous, so a single burst pass feeds both.
    static Word cache[Context*64];
#pragma HLS bind_storage variable=cache type=ram_2p impl=uram
    unsigned base=layout::KV+layer*Context*512;
    for(unsigned h=0;h<8;h++) {
        unsigned head=base+h*Context*64;
        write_floats(mem,head+pos*64,k+h*128,128);
        write_floats(mem,head+pos*64+32,v+h*128,128);
        for(unsigned i=0;i<(pos+1)*64;i++) {
#pragma HLS pipeline II=1
            cache[i]=mem[head+i];
        }
        for(unsigned twin=0;twin<2;twin++) {
            unsigned qi=(2*h+twin)*128;
            float probs[Context],mx=-3.4e38f;
            float query[128];
#pragma HLS array_partition variable=query cyclic factor=4
            for(unsigned j=0;j<128;j++) query[j]=q[qi+j];
            // Interleave four positions. Each partial sum now has sixteen
            // clocks before reuse, enough for a fully pipelined FP adder.
            for(unsigned tile=0;tile<=pos;tile+=4) {
                float acc[4][16]={};
#pragma HLS array_partition variable=acc complete dim=0
                for(unsigned i=0;i<128;i++) {
#pragma HLS pipeline II=1
#pragma HLS dependence variable=acc inter false
                    unsigned t=i%4,j=i/4;
                    Word w=cache[(tile+t)*64+j];
                    for(unsigned f=0;f<4;f++) {
#pragma HLS unroll
                        unsigned lane=(4*j+f)%16;
                        float product=query[4*j+f]*fp32((uint32_t)(w>>(32*f)));
                        float next=acc[t][lane]+product;
#pragma HLS bind_op variable=next op=fadd impl=fulldsp latency=8
                        acc[t][lane]=next;
                    }
                }
                float dot[4]={};
#pragma HLS array_partition variable=dot complete
                for(unsigned i=0;i<16;i++)
                    for(unsigned t=0;t<4;t++) {
#pragma HLS unroll
                        dot[t]+=acc[t][i];
                    }
                for(unsigned t=0;t<4;t++) if(tile+t<=pos) {
                    probs[tile+t]=dot[t]*0.08838834764831845f;
                    if(probs[tile+t]>mx) mx=probs[tile+t];
                }
            }
            float denom=0,sum[128]={};
#pragma HLS array_partition variable=sum cyclic factor=4
            for(unsigned t=0;t<=pos;t++) {
                float pr=std::exp(probs[t]-mx);
                denom+=pr;
                for(unsigned j=0;j<32;j++) {
#pragma HLS pipeline II=1
                    Word w=cache[t*64+32+j];
                    for(unsigned f=0;f<4;f++) {
#pragma HLS unroll
                        sum[4*j+f]+=pr*fp32((uint32_t)(w>>(32*f)));
                    }
                }
            }
            for(unsigned j=0;j<128;j++) {
#pragma HLS pipeline II=1
                out[qi+j]=sum[j]/denom;
            }
        }
    }
}
static void embedding(Word *mem,unsigned token,float x[2048]) {
    Word raw[36];
    for(unsigned i=0;i<36;i++) raw[i]=mem[layout::EMBED+36*token+i];
    for(unsigned g=0;g<32;g++) {
        unsigned off=g*18;
        float d=half_value((uint16_t)(raw[off/16]>>(8*(off%16))));
        for(unsigned j=0;j<64;j++) {
#pragma HLS pipeline II=1
            unsigned byte=off+2+j/4;
            unsigned q=(unsigned)(raw[byte/16]>>(8*(byte%16)+2*(j%4)))&3;
            x[64*g+j]=d*(int(q)-1);
        }
    }
}
static unsigned step(Word *p0,Word *p1,Word *p2,Word *p3,unsigned token,unsigned pos,bool output) {
#pragma HLS allocation function instances=project limit=1
#pragma HLS allocation function instances=quantize limit=1
#pragma HLS allocation function instances=norm limit=1
    static float x[Hidden],z[Hidden],q[Hidden],k[1024],v[1024],context[Hidden];
    static float gate[Feed],up[Feed],rope[128];
    static Act a[4][96];
#pragma HLS bind_storage variable=a type=ram_2p impl=lutram
#pragma HLS bind_storage variable=gate type=ram_2p impl=uram
#pragma HLS bind_storage variable=up type=ram_2p impl=uram
#pragma HLS array_partition variable=a complete dim=1
    embedding(p0,token,x);
    read_floats(p0,layout::ROPE+pos*32,rope,128);
    for(unsigned l=0;l<28;l++) {
        unsigned base=layout::LAYERS+l*layout::LAYER_STRIDE;
        norm(p0,base+layout::ATTN_NORM,x,z,Hidden);
        quantize(z,Hidden/64,a);
        project(p0,p1,p2,p3,base+layout::ATTN_Q,a,Hidden,Hidden,q);
        project(p0,p1,p2,p3,base+layout::ATTN_K,a,Hidden,1024,k);
        project(p0,p1,p2,p3,base+layout::ATTN_V,a,Hidden,1024,v);
        rotate(p0,base+layout::ATTN_Q_NORM,q,16,rope);
        rotate(p0,base+layout::ATTN_K_NORM,k,8,rope);
        for(unsigned i=0;i<1024;i++) v[i]=round_half(v[i]);
        attend(p0,l,pos,q,k,v,context);
        quantize(context,Hidden/64,a);
        project(p0,p1,p2,p3,base+layout::ATTN_OUTPUT,a,Hidden,Hidden,z);
        for(unsigned i=0;i<Hidden;i++) {
#pragma HLS pipeline II=1
            x[i]+=z[i];
        }
        norm(p0,base+layout::FFN_NORM,x,z,Hidden);
        quantize(z,Hidden/64,a);
        project(p0,p1,p2,p3,base+layout::FFN_GATE,a,Hidden,Feed,gate);
        project(p0,p1,p2,p3,base+layout::FFN_UP,a,Hidden,Feed,up);
        for(unsigned i=0;i<Feed;i++) {
#pragma HLS pipeline
            up[i]*=gate[i]/(1.f+std::exp(-gate[i]));
        }
        quantize(up,Feed/64,a);
        project(p0,p1,p2,p3,base+layout::FFN_DOWN,a,Feed,Hidden,z);
        for(unsigned i=0;i<Hidden;i++) {
#pragma HLS pipeline II=1
            x[i]+=z[i];
        }
    }
    if(!output) return 0;
    norm(p0,layout::FINAL_NORM,x,z,Hidden);
    quantize(z,Hidden/64,a);
    return project(p0,p1,p2,p3,layout::HEAD,a,Hidden,Vocab,z,true);
}

extern "C" void bonsai_decode(Word *p0,Word *p1,Word *p2,Word *p3,
                              unsigned start,unsigned prompt,unsigned generate) {
#pragma HLS interface m_axi port=p0 offset=slave bundle=ddr0 max_read_burst_length=64 num_read_outstanding=4
#pragma HLS interface m_axi port=p1 offset=slave bundle=ddr1 max_read_burst_length=64 num_read_outstanding=4
#pragma HLS interface m_axi port=p2 offset=slave bundle=ddr2 max_read_burst_length=64 num_read_outstanding=4
#pragma HLS interface m_axi port=p3 offset=slave bundle=ddr3 max_read_burst_length=64 num_read_outstanding=4
#pragma HLS interface s_axilite port=p0 bundle=control offset=0x10
#pragma HLS interface s_axilite port=p1 bundle=control offset=0x1c
#pragma HLS interface s_axilite port=p2 bundle=control offset=0x28
#pragma HLS interface s_axilite port=p3 bundle=control offset=0x34
#pragma HLS interface s_axilite port=start bundle=control offset=0x40
#pragma HLS interface s_axilite port=prompt bundle=control offset=0x48
#pragma HLS interface s_axilite port=generate bundle=control offset=0x50
#pragma HLS interface s_axilite port=return bundle=control
    p0[layout::MAIL+512]=0;
    if(!prompt || !generate || start>=Context || prompt>Context-start || generate-1>Context-start-prompt) return;
    unsigned next=0,count=0;
    for(unsigned i=0;i<prompt+generate-1;i++) {
        unsigned token=i<prompt ? (unsigned)p0[layout::MAIL+i] : next;
        if(token>=Vocab) return;
        bool emit=i+1>=prompt;
        next=step(p0,p1,p2,p3,token,start+i,emit);
        if(emit) {
            p0[layout::MAIL+256+count++]=next;
            if(end_of_generation(next)) break;
        }
    }
    p0[layout::MAIL+512]=count;
}
