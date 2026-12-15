#ifndef OS_MOD05_MEMALLOC_H
#define OS_MOD05_MEMALLOC_H

#include "os/os_types.h"

/*
 * Module 05: Contiguous & Buddy Physical Memory Allocator
 * Implements:
 *   1. Variable-Partition Contiguous Allocator supporting First-Fit,
 *      Best-Fit, Worst-Fit, and Next-Fit with splitting, bidirectional
 *      free-block coalescing, compaction, and external fragmentation metrics.
 *   2. Power-of-2 Binary Buddy Allocator supporting recursive block
 *      splitting and XOR-address buddy coalescing with internal fragmentation
 *      accounting.
 */

typedef enum {
  MEM_FIRST_FIT = 0,
  MEM_BEST_FIT  = 1,
  MEM_WORST_FIT = 2,
  MEM_NEXT_FIT  = 3
} MemFitPolicy;

typedef struct {
  os_u32 base;
  os_u32 size;
  os_u8  is_free;
  os_s32 owner_pid;
} MemBlock;

typedef struct {
  MemFitPolicy policy;
  os_u32       total_bytes;
  MemBlock     blocks[OS_MAX_MEM_BLOCKS];
  os_u32       block_count;
  os_u32       next_fit_idx;

  /* Telemetry */
  os_u32 alloc_calls;
  os_u32 free_calls;
  os_u32 failed_allocs;
  os_u32 splits;
  os_u32 coalesces;
  os_u32 compactions;
} OsContigAlloc;

typedef struct {
  os_u32 total_bytes;
  os_u32 used_bytes;
  os_u32 free_bytes;
  os_u32 largest_free_block;
  os_u32 free_block_count;
  os_u32 ext_frag_x100; /* External fragmentation in hundredths of a percent */
} MemStats;

/* Power-of-2 Buddy Allocator */
typedef struct {
  os_u32 min_block_bytes; /* Size of order-0 leaf block */
  os_u32 max_order;       /* <= OS_BUDDY_MAX_ORDER */
  os_u32 total_bytes;

  /*
   * Tree state stored flat over leaf indices [0 .. (1<<max_order)-1]:
   *   block_state[i] == 0: not a block head (inside a larger block)
   *   block_state[i] == 1: FREE block head of order block_order[i]
   *   block_state[i] == 2: ALLOCATED block head of order block_order[i]
   */
  os_u8  block_state[OS_BUDDY_LEAF_COUNT];
  os_u8  block_order[OS_BUDDY_LEAF_COUNT];
  os_u32 req_bytes[OS_BUDDY_LEAF_COUNT];

  /* Telemetry */
  os_u32 alloc_calls;
  os_u32 free_calls;
  os_u32 failed_allocs;
  os_u32 splits;
  os_u32 merges;
  os_u32 allocated_bytes;
  os_u32 requested_bytes;
} OsBuddyAlloc;

/* Contiguous Allocator API */
os_s32      mem_contig_init(OsContigAlloc *ca, os_u32 total_bytes, MemFitPolicy policy);
os_s32      mem_contig_alloc(OsContigAlloc *ca, os_s32 pid, os_u32 size, os_u32 *addr_out);
os_s32      mem_contig_free(OsContigAlloc *ca, os_u32 addr);
os_u32      mem_contig_compact(OsContigAlloc *ca);
void        mem_contig_stats(const OsContigAlloc *ca, MemStats *out);
const char *mem_fit_policy_name(MemFitPolicy policy);

/* Buddy System Allocator API */
os_s32 buddy_init(OsBuddyAlloc *ba, os_u32 min_block_bytes, os_u32 max_order);
os_s32 buddy_alloc(OsBuddyAlloc *ba, os_u32 size, os_u32 *addr_out);
os_s32 buddy_free(OsBuddyAlloc *ba, os_u32 addr);
os_u32 buddy_internal_frag_bytes(const OsBuddyAlloc *ba);
os_u32 buddy_free_blocks_at_order(const OsBuddyAlloc *ba, os_u32 order);

#endif /* OS_MOD05_MEMALLOC_H */
