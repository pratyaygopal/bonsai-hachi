#pragma once
#include <stdbool.h>
#include <stddef.h>

// Native GGUF Q2_0 weight rows and ggml Q8_0 activation columns.
// Returns true when the FPGA used its packed ternary decoder.
bool bonsai_project(const void *weights, unsigned width, unsigned rows, const void *q8, size_t x_stride,
                    unsigned columns, float *out, size_t dst_stride);
