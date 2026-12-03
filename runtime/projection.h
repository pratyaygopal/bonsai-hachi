#pragma once
#include <stddef.h>

// Native GGUF Q2_0 weight rows and ggml Q8_0 activation columns.
void bonsai_project(const void *weights, unsigned width, unsigned rows, const void *q8, size_t x_stride,
                    unsigned columns, float *out, size_t dst_stride);
