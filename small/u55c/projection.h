// Each 256-bit beat carries either all sixteen scales or two packed rows.
// Every bank keeps its quarter of a matrix at the same bank-local address.
#if defined(__SYNTHESIS__) || defined(BONSAI_RTL_TYPE)
using WideStream = hls::stream<WeightBeat>;
static void read_beats(const WeightBeat *src, unsigned beats, WideStream &stream) {
    for (unsigned i=0; i<beats; ++i) {
#pragma HLS pipeline II=1
        stream.write(src[i]);
    }
}
#else
struct WideStream {
    const WeightBeat *src;
    WeightBeat read() { return *src++; }
};
#endif

static void reduce_pairs(WideStream &stream, const Act a[96], unsigned groups, unsigned rows,
                         unsigned valid, bool head, float *out, Winner &winner) {
    float sum[16];
#pragma HLS array_partition variable=sum complete
    unsigned keys[2]={}, best_rows[2]={};
#pragma HLS array_partition variable=keys complete
#pragma HLS array_partition variable=best_rows complete
    WeightBeat scales;
    unsigned phase=0, group=0, row=0;
    for (unsigned i=0; i<(rows/16)*groups*9; ++i) {
#pragma HLS pipeline II=1
#pragma HLS dependence variable=sum inter false
        WeightBeat beat=stream.read();
        if (phase==0) {
            scales=beat;
        } else {
            Act act=a[group];
#pragma HLS array_partition variable=act.octet complete
            for (unsigned side=0; side<2; ++side) {
#pragma HLS unroll
                unsigned lane=2*(phase-1)+side;
                Word codes=beat_word(beat,side);
                int lo=dot_half((uint64_t)codes,act.octet);
                int hi=dot_half((uint64_t)(codes>>64),act.octet+4);
                float d=half_value((uint16_t)(beat_word(scales,lane/8)>>(16*(lane%8))));
                float value=(group ? sum[lane] : 0.f)+d*(act.scale[0]*lo+act.scale[1]*hi);
                sum[lane]=value;
                if (group+1==groups) {
                    if (!head) out[row+lane]=value;
                    unsigned b=bits(value), key=b^((b>>31)?0xffffffffu:0x80000000u);
                    if (row+lane<valid && key>keys[side]) {
                        keys[side]=key;
                        best_rows[side]=row+lane;
                    }
                }
            }
        }
        if (++phase==9) {
            phase=0;
            if (++group==groups) { group=0; row+=16; }
        }
    }
    unsigned side=keys[1]>keys[0] || (keys[1]==keys[0] && best_rows[1]<best_rows[0]);
    unsigned key=keys[side];
    winner.score=fp32(key^((key>>31)?0x80000000u:0xffffffffu));
    winner.row=best_rows[side];
}

template<unsigned Port>
static void wide_stripe(const WeightBeat *bank, unsigned base, const Act a[96],
                        unsigned groups, unsigned rows, unsigned valid, bool head,
                        float *out, Winner &winner) {
#pragma HLS inline off
#if defined(__SYNTHESIS__) || defined(BONSAI_RTL_TYPE)
#pragma HLS dataflow
    WideStream stream;
#pragma HLS stream variable=stream depth=128
    read_beats(bank+base/8, (rows/16)*groups*9, stream);
#else
    WideStream stream={bank+base/8};
#endif
    reduce_pairs(stream,a,groups,rows,valid,head,out,winner);
}

static void parallel(const WeightBeat *p0,const WeightBeat *p1,const WeightBeat *p2,
                     const WeightBeat *p3,unsigned base,Act a[4][96],unsigned groups,
                     unsigned rows,unsigned actual,bool head,float out[4][1536],Winner wins[4]) {
#pragma HLS inline off
#pragma HLS dataflow
#pragma HLS array_partition variable=a complete dim=1
#pragma HLS array_partition variable=out complete dim=1
#pragma HLS array_partition variable=out cyclic factor=2 dim=2
#pragma HLS array_partition variable=wins complete
    wide_stripe<0>(p0,base,a[0],groups,rows,rows,head,out[0],wins[0]);
    wide_stripe<1>(p1,base,a[1],groups,rows,rows,head,out[1],wins[1]);
    wide_stripe<2>(p2,base,a[2],groups,rows,rows,head,out[2],wins[2]);
    wide_stripe<3>(p3,base,a[3],groups,rows,actual-3*rows,head,out[3],wins[3]);
}
