// C simulation against real rows of the pinned GGUF in both FPGA formats.
// Build with the Vitis ap_int headers and hardware/bonsai.cpp.
#include <ap_int.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <stdexcept>
#include <vector>

using word = ap_uint<128>;
extern "C" void bonsai(word *, unsigned, unsigned, unsigned, unsigned, unsigned, bool);

static std::vector<uint8_t> read_at(FILE *f, uint64_t offset, size_t count) {
    std::vector<uint8_t> bytes(count);
    if (fseeko(f, offset, SEEK_SET) || fread(bytes.data(), 1, count, f) != count)
        throw std::runtime_error("short fixture read");
    return bytes;
}

static void store(std::vector<word> &mem, unsigned start, const std::vector<uint8_t> &bytes) {
    for (size_t i = 0; i < bytes.size(); ++i)
        mem[start + i/16].range(8*(i%16)+7, 8*(i%16)) = bytes[i];
}

static double half(uint16_t h) {
    unsigned exponent = (h >> 10) & 31;
    return (h & 32768 ? -1 : 1) * (exponent ? std::ldexp(1024 + (h & 1023), static_cast<int>(exponent) - 25)
                                            : std::ldexp(h & 1023, -24));
}

int main(int argc, char **argv) {
    const char *native_path = argc == 3 ? argv[1] : std::getenv("BONSAI_TEST_GGUF");
    const char *packed_path = argc == 3 ? argv[2] : std::getenv("BONSAI_TEST_TRITS");
    if (!native_path || !packed_path) return 2;
    FILE *native = fopen(native_path,"rb"), *packed = fopen(packed_path,"rb");
    if (!native || !packed) return 1;
    constexpr unsigned rows = 7, a = 0, out = 1600, w = 1664;
    const struct { unsigned width; uint64_t offset; } cases[] = {
        {5120,726303072}, {17408,749916512}, {6144,827270368}
    };
    for (auto c : cases) {
        unsigned groups = c.width/64;
        // Skip a row to check requests into the middle of a tensor.
        uint64_t offset = c.offset + groups*18;
        auto q = read_at(native, offset, rows*groups*18);
        auto trits = read_at(packed, offset*5/6, rows*groups*15);
        std::vector<word> mem(4096);
        std::vector<uint8_t> acts(groups*80);
        std::vector<double> ref(rows);
        for (unsigned g=0; g<groups; ++g) {
            for (unsigned i=0; i<64; ++i) acts[g*80+i] = (i*31+g*13)%256;
            float scales[] = {0.03125f,-0.0078125f};
            memcpy(&acts[g*80+64],scales,sizeof scales);
            for (unsigned r=0; r<rows; ++r) {
                auto p = &q[(r*groups+g)*18];
                double weighted = 0;
                for (unsigned i=0; i<64; ++i) {
                    int code = (p[2+i/4] >> (2*(i%4))) & 3;
                    weighted += (code-1) * (int8_t)acts[g*80+i] * scales[i/32];
                }
                ref[r] += half(p[0] | unsigned(p[1])<<8) * weighted;
            }
        }
        store(mem,a,acts);
        std::vector<uint32_t> first(rows);
        for (bool compact : {false,true}) {
            store(mem,w,compact ? trits : q);
            bonsai(mem.data(),w,a,out,groups,rows,compact);
            for (unsigned r=0; r<rows; ++r) {
                uint32_t bits = mem[out+r].to_uint();
                float y;
                memcpy(&y,&bits,4);
                if (!std::isfinite(y) || std::abs(y-ref[r])>0.00005*(1+std::abs(ref[r])) ||
                    (compact && bits != first[r])) {
                    fprintf(stderr,"width %u row %u compact %d: %.9g versus %.9g\n",c.width,r,compact,y,ref[r]);
                    return 1;
                }
                first[r]=bits;
            }
        }
        printf("width %u: %u rows match the independent reference and both encodings agree bitwise\n",c.width,rows);
    }
    fclose(packed);
    fclose(native);
}
