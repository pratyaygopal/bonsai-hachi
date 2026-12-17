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
#ifdef BONSAI_U55C
#include "u55c/hbm.h"
#include "u55c/projection.h"
#else
using WeightBeat = Word;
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
static void parallel(const Word *p0,const Word *p1,const Word *p2,const Word *p3,unsigned base,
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

#endif

static unsigned project(const WeightBeat *p0,const WeightBeat *p1,const WeightBeat *p2,const WeightBeat *p3,unsigned base,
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
// Each compressed KV record holds eight BF16 group scales, eight words of
// low nibbles and four words of high bit pairs. Each group has 32 values.
static void store_q6(Word *mem,unsigned base,const float *k,const float *v) {
    Word record[13]={};
    for(unsigned g=0;g<8;g++) {
        float x[32];
        float peak=0;
        for(unsigned j=0;j<32;j++) {
#pragma HLS pipeline II=1
            unsigned i=(g%4)*32+j;
            x[j]=g<4 ? k[i] : v[i];
            float z=std::fabs(x[j]);
            if(z>peak) peak=z;
        }
        uint32_t scale_bits=bits(peak/31.f);
        unsigned scale=(scale_bits+0x7fffu+((scale_bits>>16)&1))>>16;
        record[0] |= Word(scale)<<(16*g);
        float inv=scale ? 1.f/fp32(scale<<16) : 0.f;
        Word low=0;
        uint64_t high=0;
        for(unsigned j=0;j<32;j++) {
#pragma HLS pipeline II=1
            float z=x[j]*inv;
            int level=(int)(z+(z<0 ? -.5f : .5f));
            unsigned code=(level < -31 ? -31 : level > 31 ? 31 : level)+32;
            low |= Word(code&15)<<(4*j);
            high |= uint64_t(code>>4)<<(2*j);
        }
        record[1+g]=low;
        record[9+g/2] |= Word(high)<<(64*(g%2));
    }
    for(unsigned i=0;i<13;i++) mem[base+i]=record[i];
}
static void load_page(const Word *mem,unsigned head,unsigned start,unsigned live,
                      Word cache[PagePositions*64]) {
    unsigned base=head+kv_words(start);
    if(start<ExactPrefix) {
        for(unsigned i=0;i<live*64;i++) {
#pragma HLS pipeline II=1
            cache[i]=mem[base+i];
        }
        return;
    }
    Word packed[PagePositions*13];
#pragma HLS bind_storage variable=packed type=ram_2p impl=bram
    for(unsigned i=0;i<live*13;i++) {
#pragma HLS pipeline II=1
        packed[i]=mem[base+i];
    }
    for(unsigned t=0;t<live;t++) {
        Word scales=packed[t*13];
        for(unsigned g=0;g<8;g++) {
            float scale=fp32(uint32_t((uint16_t)(scales>>(16*g)))<<16);
            Word low=packed[t*13+1+g];
            uint64_t high=(uint64_t)(packed[t*13+9+g/2]>>(64*(g%2)));
            for(unsigned j=0;j<8;j++) {
#pragma HLS pipeline II=1
                Word w=0;
                for(unsigned f=0;f<4;f++) {
#pragma HLS unroll
                    unsigned i=4*j+f;
                    unsigned code=((unsigned)(low>>(4*i))&15) | (((high>>(2*i))&3)<<4);
                    w |= Word(bits((int(code)-32)*scale))<<(32*f);
                }
                cache[t*64+g*8+j]=w;
            }
        }
    }
}
static void attend_page(const Word cache[PagePositions*64],unsigned live,const float *q,
                        bool first,float &previous_max,float &denom,float sum[128]) {
#pragma HLS inline off
    float probs[PagePositions],mx=first ? -3.4e38f : previous_max;
    float query[128];
#pragma HLS array_partition variable=query cyclic factor=4
    for(unsigned j=0;j<128;j++) query[j]=q[j];
    // Interleave four positions. Each partial sum now has sixteen
    // clocks before reuse, enough for a fully pipelined FP adder.
    for(unsigned tile=0;tile<live;tile+=4) {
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
        for(unsigned t=0;t<4;t++) if(tile+t<live) {
            probs[tile+t]=dot[t]*0.08838834764831845f;
            if(probs[tile+t]>mx) mx=probs[tile+t];
        }
    }
    // Rescale the accumulated softmax numerator and denominator when the
    // running maximum increases. No history is discarded at a page boundary.
    float factor=first ? 0.f : std::exp(previous_max-mx);
    previous_max=mx;
    denom=first ? 0.f : denom*factor;
    for(unsigned j=0;j<128;j++) {
#pragma HLS pipeline II=1
        sum[j]=first ? 0.f : sum[j]*factor;
    }
    for(unsigned t=0;t<live;t++) {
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
}
static void attend(Word *mem,unsigned layer,unsigned pos,float q[2048],
                   const float k[1024],const float v[1024],float out[2048],
                   unsigned stride=HeadWords) {
    static_assert(ExactPrefix%PagePositions==0,"cache format must change at a page boundary");
    static Word cache[PagePositions*64];
#pragma HLS bind_storage variable=cache type=ram_2p impl=uram
    for(unsigned h=0;h<8;h++) {
        unsigned head=layout::KV+(layer*8+h)*stride;
        unsigned entry=head+kv_words(pos);
        if(pos<ExactPrefix) {
            write_floats(mem,entry,k+h*128,128);
            write_floats(mem,entry+32,v+h*128,128);
        } else store_q6(mem,entry,k+h*128,v+h*128);
        float mx[2]={},den[2]={},sum[2][128];
#pragma HLS array_partition variable=sum cyclic factor=4 dim=2
        for(unsigned start=0;start<=pos;start+=PagePositions) {
            unsigned left=pos-start+1,live=left<PagePositions ? left : PagePositions;
            load_page(mem,head,start,live,cache);
            for(unsigned twin=0;twin<2;twin++)
                attend_page(cache,live,q+(2*h+twin)*128,start==0,mx[twin],den[twin],sum[twin]);
        }
        for(unsigned twin=0;twin<2;twin++)
            for(unsigned j=0;j<128;j++) {
#pragma HLS pipeline II=1
                out[(2*h+twin)*128+j]=sum[twin][j]/den[twin];
            }
    }
}
static void embedding(Word *mem,unsigned token,float x[2048]) {
    // Embeddings are tied. Gather one row from the striped vocabulary head.
    unsigned row=token%16,base=layout::HEAD+(token/16)*32*18;
    for(unsigned g=0;g<32;g++) {
        Word scales=mem[base+g*18+row/8];
        float d=half_value((uint16_t)(scales>>(16*(row%8))));
        Word codes=mem[base+g*18+2+row];
        for(unsigned j=0;j<64;j++) {
#pragma HLS pipeline II=1
            x[64*g+j]=d*(int((unsigned)(codes>>(2*j))&3)-1);
        }
    }
}
static unsigned step(Word *state,const WeightBeat *p0,const WeightBeat *p1,
                     const WeightBeat *p2,const WeightBeat *p3,unsigned token,unsigned pos,bool output) {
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
    embedding(state,token,x);
    read_floats(state,layout::ROPE+pos*32,rope,128);
    for(unsigned l=0;l<28;l++) {
        unsigned base=layout::LAYERS+l*layout::LAYER_STRIDE;
        norm(state,base+layout::ATTN_NORM,x,z,Hidden);
        quantize(z,Hidden/64,a);
        project(p0,p1,p2,p3,base+layout::ATTN_Q,a,Hidden,Hidden,q);
        project(p0,p1,p2,p3,base+layout::ATTN_K,a,Hidden,1024,k);
        project(p0,p1,p2,p3,base+layout::ATTN_V,a,Hidden,1024,v);
        rotate(state,base+layout::ATTN_Q_NORM,q,16,rope);
        rotate(state,base+layout::ATTN_K_NORM,k,8,rope);
        for(unsigned i=0;i<1024;i++) v[i]=round_half(v[i]);
        attend(state,l,pos,q,k,v,context);
        quantize(context,Hidden/64,a);
        project(p0,p1,p2,p3,base+layout::ATTN_OUTPUT,a,Hidden,Hidden,z);
        for(unsigned i=0;i<Hidden;i++) {
#pragma HLS pipeline II=1
            x[i]+=z[i];
        }
        norm(state,base+layout::FFN_NORM,x,z,Hidden);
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
    norm(state,layout::FINAL_NORM,x,z,Hidden);
    quantize(z,Hidden/64,a);
    return project(p0,p1,p2,p3,layout::HEAD,a,Hidden,Vocab,z,true);
}

#ifdef BONSAI_U55C
extern "C" void bonsai_hbm(Word *state,const WeightBeat *p0,const WeightBeat *p1,
                           const WeightBeat *p2,const WeightBeat *p3,
                           unsigned start,unsigned prompt,unsigned generate) {
#pragma HLS interface m_axi port=state bundle=state_mem offset=slave max_widen_bitwidth=128
#pragma HLS interface m_axi port=p0 bundle=weights0 offset=slave max_read_burst_length=64 num_read_outstanding=8 max_widen_bitwidth=256
#pragma HLS interface m_axi port=p1 bundle=weights1 offset=slave max_read_burst_length=64 num_read_outstanding=8 max_widen_bitwidth=256
#pragma HLS interface m_axi port=p2 bundle=weights2 offset=slave max_read_burst_length=64 num_read_outstanding=8 max_widen_bitwidth=256
#pragma HLS interface m_axi port=p3 bundle=weights3 offset=slave max_read_burst_length=64 num_read_outstanding=8 max_widen_bitwidth=256
#else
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
    Word *state=p0;
#endif
    state[CountWord]=0;
    if(!prompt || !generate || start>=Context || prompt>Context-start || generate-1>Context-start-prompt) return;
    unsigned next=0,count=0;
    for(unsigned i=0;i<prompt+generate-1;i++) {
        unsigned token=i<prompt ? (unsigned)state[layout::MAIL+i] : next;
        if(token>=Vocab) return;
        bool emit=i+1>=prompt;
        next=step(state,p0,p1,p2,p3,token,start+i,emit);
        if(emit) {
            state[OutputBase+count++]=next;
            if(end_of_generation(next)) break;
        }
    }
    state[CountWord]=count;
}
