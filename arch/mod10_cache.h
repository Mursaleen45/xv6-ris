#ifndef ARCH_MOD10_CACHE_H
#define ARCH_MOD10_CACHE_H

#include "arch/arch_types.h"

/*
 * Module 10: Configurable L1 Data Cache Controller + Backing DMEM
 * - Direct-mapped (1-way) or N-way Set-Associative (2-way / 4-way)
 * - Write-Back + Write-Allocate (with dirty eviction writeback) or Write-Through
 * - True LRU replacement policy
 * - Configurable hit latency and miss penalty cycles
 */

int      cache_init(L1Cache *cache,
                    arch_u32 num_sets,
                    arch_u32 num_ways,
                    arch_u32 block_size,
                    CacheWritePolicy policy,
                    arch_u32 hit_latency,
                    arch_u32 miss_penalty);
int      cache_read(L1Cache *cache,
                    arch_u32 addr,
                    arch_u32 size,
                    arch_u32 *val_out,
                    arch_u32 *latency_out);
int      cache_write(L1Cache *cache,
                     arch_u32 addr,
                     arch_u32 size,
                     arch_u32 val,
                     arch_u32 *latency_out);
void     cache_flush_all(L1Cache *cache);
void     cache_mem_write_word_direct(L1Cache *cache, arch_u32 addr, arch_u32 word);
arch_u32 cache_mem_read_word_direct(const L1Cache *cache, arch_u32 addr);
arch_u32 cache_hit_rate_x100(const L1Cache *cache);

#endif /* ARCH_MOD10_CACHE_H */
