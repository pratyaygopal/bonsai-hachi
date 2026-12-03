#pragma once
#include <stddef.h>
#include <stdint.h>

void weight_source_init(void);
int weight_source_matches(unsigned major_id, unsigned minor_id, uint64_t inode);
void weight_source_read(uint64_t offset, volatile uint64_t *dst, size_t bytes);
