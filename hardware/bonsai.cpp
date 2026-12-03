#include <ap_int.h>
#include <stdint.h>

// One 128-bit AXI port to reserved PS DDR. All offsets are in 16-byte words.
using word = ap_uint<128>;
constexpr int max_groups = 272; // widest projection: 17408 inputs

static float from_bits(uint32_t bits) {
    union { uint32_t u; float f; } value;
    value.u = bits;
    return value.f;
}

static float half_scale(ap_uint<16> raw) {
    unsigned e = raw.range(14, 10);
    unsigned m = raw.range(9, 0);
    // Q2 scales from the GGUF are finite. Preserve signed and subnormal scales.
    if (e == 0) {
        float f = (float)m * 0x1p-24f;
        return raw[15] ? -f : f;
    }
    return from_bits(((uint32_t)raw[15] << 31) | ((e + 112) << 23) | (m << 13));
}

static int dot32(ap_uint<64> codes, ap_uint<256> acts) {
#pragma HLS inline
    int sum = 0;
    for (int i = 0; i < 32; ++i) {
#pragma HLS unroll
        int a = (ap_int<8>)acts.range(i * 8 + 7, i * 8);
        ap_uint<2> code = codes.range(i * 2 + 1, i * 2);
        sum += code == 0 ? -a : code == 1 ? 0 : code == 2 ? a : 2 * a;
    }
    return sum;
}

// Five base-3 digits fit in a byte (3^5 = 243). Each ROM output supplies
// the original five two-bit codes in their original lane order.
struct TritTable {
    uint16_t codes[256] = {};
    constexpr TritTable() {
        for (unsigned byte = 0; byte < 243; ++byte) {
            unsigned value = byte;
            for (unsigned lane = 0; lane < 5; ++lane) {
                codes[byte] |= (value % 3) << (2 * lane);
                value /= 3;
            }
        }
    }
};

static ap_uint<128> expand_trits(ap_uint<104> packed) {
#pragma HLS inline
    static constexpr TritTable table{};
    ap_uint<130> codes;
    for (int i = 0; i < 13; ++i) {
#pragma HLS unroll
        codes.range(i*10+9, i*10) = table.codes[(unsigned)packed.range(i*8+7, i*8)];
    }
    return codes.range(127,0);
}

extern "C" void bonsai(word *mem, unsigned weights, unsigned activation,
                       unsigned output, unsigned groups, unsigned rows, bool compact) {
#pragma HLS interface m_axi port=mem offset=slave bundle=ddr depth=134217728 max_read_burst_length=64
#pragma HLS interface s_axilite port=mem bundle=control offset=0x10
#pragma HLS interface s_axilite port=weights bundle=control offset=0x20
#pragma HLS interface s_axilite port=activation bundle=control offset=0x28
#pragma HLS interface s_axilite port=output bundle=control offset=0x30
#pragma HLS interface s_axilite port=groups bundle=control offset=0x38
#pragma HLS interface s_axilite port=rows bundle=control offset=0x40
#pragma HLS interface s_axilite port=compact bundle=control offset=0x48
#pragma HLS interface s_axilite port=return bundle=control
    if (!groups || groups > max_groups || (groups & 7) || (compact && (groups & 15)) || !rows || rows > 4096) return;
    ap_uint<512> a[max_groups];
    ap_uint<64> scales[max_groups];
    for (unsigned g = 0; g < groups; ++g) {
        ap_uint<512> v;
        for (int k = 0; k < 4; ++k) v.range(k*128+127, k*128) = mem[activation+5*g+k];
        a[g] = v;
        scales[g] = mem[activation+5*g+4].range(63, 0);
    }
    const unsigned row_words = compact ? (groups / 16) * 15 : (groups / 8) * 9;
    for (unsigned r = 0; r < rows; ++r) {
        word packed[(max_groups / 8) * 9 + 1];
#pragma HLS bind_storage variable=packed type=ram_2p impl=bram
        for (unsigned w = 0; w < row_words; ++w) {
#pragma HLS pipeline II=1
            packed[w] = mem[weights + r * row_words + w];
        }
        packed[row_words] = 0; // lookahead on the final aligned block
        float partial[16] = {};
#pragma HLS array_partition variable=partial complete
        for (unsigned g = 0; g < groups; ++g) {
#pragma HLS pipeline II=1
            unsigned byte = compact ? g * 15 : g * 18;
            unsigned idx = byte >> 4;
            ap_uint<256> pair = (packed[idx+1], packed[idx]);
            ap_uint<144> block = pair >> ((byte & 15) * 8);
            if (compact) block.range(143,16) = expand_trits(block.range(119,16));
            ap_uint<512> x = a[g];
            float s0 = from_bits(scales[g].range(31,0));
            float s1 = from_bits(scales[g].range(63,32));
            int lo = dot32(block.range(79,16), x.range(255,0));
            int hi = dot32(block.range(143,80), x.range(511,256));
            partial[g & 15] += half_scale(block.range(15,0)) * (lo*s0 + hi*s1);
        }
        float total = 0;
        for (int p = 0; p < 16; ++p) total += partial[p];
        union { uint32_t u; float f; } result;
        result.f = total;
        mem[output+r] = result.u;
    }
}
