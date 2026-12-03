#define _POSIX_C_SOURCE 200809L
#include "projection.h"
#include "ggml-cpu.h"
#include <fcntl.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

// Reference from the same ggml ARM archive used by the deployed runtime.
void ggml_vec_dot_q2_0_q8_0(int, float *, size_t, const void *, size_t, const void *, size_t, int);
static double seconds(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
}

int main(int argc, char **argv) {
    if (argc != 2 && argc != 3) {
        fprintf(stderr, "usage: check pinned-model.gguf [bonsai-trit-v1.bin]\n");
        return 2;
    }
    if (argc == 3) {
        if (setenv("BONSAI_LOCAL_GGUF", argv[1], 1) || setenv("BONSAI_PACKED_FILE", argv[2], 1))
            return 1;
    }
    int fd = open(argv[1], O_RDONLY);
    struct stat st;
    if (fd < 0 || fstat(fd, &st) || st.st_size != INT64_C(7673194848))
        return 1;
    char *model = mmap(NULL, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    if (model == MAP_FAILED)
        return 1;
    ggml_cpu_init();
    // Data offsets from GGUFReader on the pinned and SHA-verified checkpoint.
    const struct {
        const char *name;
        size_t offset;
        unsigned width;
    } cases[] = {
        {"blk.0.attn_gate.weight", 726303072, 5120},
        {"blk.0.ffn_down.weight", 749916512, 17408},
        {"blk.0.ssm_out.weight", 827270368, 6144},
    };
    enum { rows = 4101, columns = 2 }; // cross a hardware tile, including a five-row tail
    for (size_t t = 0; t < sizeof cases / sizeof *cases; ++t) {
        unsigned width = cases[t].width;
        size_t xbytes = width / 32 * 34, rowbytes = width / 64 * 18;
        uint8_t *q8 = malloc(columns * xbytes);
        float *ref = malloc(columns * rows * sizeof *ref), *got = malloc(columns * rows * sizeof *got);
        if (!q8 || !ref || !got)
            return 1;
        uint32_t rng = 23;
        for (size_t i = 0; i < columns * xbytes; i += 34) {
            uint16_t scale = i % 119 == 0 ? 13 : 0x2000 + (i % 1024);
            memcpy(q8 + i, &scale, 2);
            for (int j = 0; j < 32; ++j) {
                rng = 1664525 * rng + 1013904223;
                q8[i + 2 + j] = rng >> 24;
            }
        }
        char *w = model + cases[t].offset;
        double start = seconds();
        for (int c = 0; c < columns; ++c)
            for (int r = 0; r < rows; ++r) {
                ggml_vec_dot_q2_0_q8_0(width, ref + c * rows + r, 0, w + r * rowbytes, 0,
                                       q8 + c * xbytes, 0, 1);
            }
        double reference = seconds() - start;
        for (int run = 0; run < 2; ++run) {
            start = seconds();
            bool packed = bonsai_project(w, width, rows, q8, xbytes, columns, got, rows * sizeof(float));
            if (packed != (argc == 3)) {
                fprintf(stderr, "%s: FPGA used the wrong weight encoding\n", cases[t].name);
                return 1;
            }
            double elapsed = seconds() - start, max_abs = 0;
            for (unsigned i = 0; i < rows * columns; ++i) {
                double error = fabs((double)got[i] - ref[i]);
                if (!isfinite(error) || error > 0.00005 * (1 + fabs(ref[i]))) {
                    fprintf(stderr, "%s output %u: hw %.9g, ggml %.9g\n", cases[t].name, i, got[i],
                            ref[i]);
                    return 1;
                }
                if (error > max_abs)
                    max_abs = error;
            }
            printf("%s %s %u rows x %u x %u columns: max_abs=%.9g FPGA=%.6fs CPU_reference=%.6fs\n",
                   cases[t].name, run ? "warm" : "cold", rows, width, columns, max_abs, elapsed,
                   reference);
        }
        free(q8);
        free(ref);
        free(got);
    }
    return 0;
}
