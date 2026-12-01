#include "arch/mod10_cache.h"

static int
is_power_of_two(arch_u32 x)
{
  return (x != 0) && ((x & (x - 1u)) == 0);
}

static arch_u32
log2_u32(arch_u32 x)
{
  arch_u32 p = 0;
  while (x > 1u) {
    x >>= 1;
    p++;
  }
  return p;
}

int
cache_init(L1Cache *cache,
           arch_u32 num_sets,
           arch_u32 num_ways,
           arch_u32 block_size,
           CacheWritePolicy policy,
           arch_u32 hit_latency,
           arch_u32 miss_penalty)
{
  if (!cache ||
      !is_power_of_two(num_sets) || num_sets > ARCH_CACHE_MAX_SETS ||
      num_ways == 0 || num_ways > ARCH_CACHE_MAX_WAYS ||
      !is_power_of_two(block_size) || block_size < 4 || block_size > ARCH_CACHE_MAX_BLK) {
    return -1;
  }

  arch_zero(cache, sizeof(*cache));
  cache->num_sets     = num_sets;
  cache->num_ways     = num_ways;
  cache->block_size   = block_size;
  cache->write_policy = policy;
  cache->hit_latency  = (hit_latency == 0) ? 1u : hit_latency;
  cache->miss_penalty = (miss_penalty < cache->hit_latency) ? cache->hit_latency : miss_penalty;
  return 0;
}

static void
writeback_line(L1Cache *cache, arch_u32 set_idx, CacheLine *line)
{
  arch_u32 off_bits = log2_u32(cache->block_size);
  arch_u32 set_bits = log2_u32(cache->num_sets);
  arch_u32 base_addr = ((line->tag << set_bits) | set_idx) << off_bits;

  for (arch_u32 i = 0; i < cache->block_size; i++) {
    if (base_addr + i < ARCH_DMEM_BYTES) {
      cache->mem[base_addr + i] = line->data[i];
    }
  }
  line->dirty = 0;
  cache->writebacks++;
}

static CacheLine *
cache_lookup_or_fill(L1Cache *cache, arch_u32 addr, arch_u8 *is_hit)
{
  arch_u32 off_bits = log2_u32(cache->block_size);
  arch_u32 set_bits = log2_u32(cache->num_sets);
  arch_u32 set_idx  = (addr >> off_bits) & (cache->num_sets - 1u);
  arch_u32 tag      = addr >> (off_bits + set_bits);

  cache->lru_clock++;

  /* Search all ways for a tag hit */
  for (arch_u32 w = 0; w < cache->num_ways; w++) {
    CacheLine *line = &cache->sets[set_idx][w];
    if (line->valid && line->tag == tag) {
      line->lru_tick = cache->lru_clock;
      *is_hit = 1;
      cache->hits++;
      return line;
    }
  }

  /* Cache miss: select an invalid line or the Least Recently Used (LRU) way */
  *is_hit = 0;
  cache->misses++;

  arch_u32 victim_w = 0;
  arch_u8 found_empty = 0;
  for (arch_u32 w = 0; w < cache->num_ways; w++) {
    if (!cache->sets[set_idx][w].valid) {
      victim_w = w;
      found_empty = 1;
      break;
    }
  }

  if (!found_empty) {
    arch_u32 min_tick = cache->sets[set_idx][0].lru_tick;
    victim_w = 0;
    for (arch_u32 w = 1; w < cache->num_ways; w++) {
      if (cache->sets[set_idx][w].lru_tick < min_tick) {
        min_tick = cache->sets[set_idx][w].lru_tick;
        victim_w = w;
      }
    }
    cache->evictions++;
    if (cache->sets[set_idx][victim_w].dirty) {
      writeback_line(cache, set_idx, &cache->sets[set_idx][victim_w]);
    }
  }

  /* Fill victim line from backing DMEM */
  CacheLine *victim = &cache->sets[set_idx][victim_w];
  arch_u32 block_base = addr & ~(cache->block_size - 1u);
  for (arch_u32 i = 0; i < cache->block_size; i++) {
    victim->data[i] = (block_base + i < ARCH_DMEM_BYTES) ? cache->mem[block_base + i] : 0;
  }
  victim->valid    = 1;
  victim->dirty    = 0;
  victim->tag      = tag;
  victim->lru_tick = cache->lru_clock;

  return victim;
}

int
cache_read(L1Cache *cache,
           arch_u32 addr,
           arch_u32 size,
           arch_u32 *val_out,
           arch_u32 *latency_out)
{
  if (!cache || !val_out || (size != 1 && size != 2 && size != 4) ||
      addr + size > ARCH_DMEM_BYTES || (addr & (size - 1u)) != 0) {
    return -1;
  }

  cache->reads++;
  arch_u8 is_hit = 0;
  CacheLine *line = cache_lookup_or_fill(cache, addr, &is_hit);
  arch_u32 offset = addr & (cache->block_size - 1u);

  arch_u32 val = 0;
  for (arch_u32 i = 0; i < size; i++) {
    val |= ((arch_u32)line->data[offset + i]) << (8u * i);
  }

  *val_out = val;
  if (latency_out) {
    *latency_out = is_hit ? cache->hit_latency : cache->miss_penalty;
  }
  return 0;
}

int
cache_write(L1Cache *cache,
            arch_u32 addr,
            arch_u32 size,
            arch_u32 val,
            arch_u32 *latency_out)
{
  if (!cache || (size != 1 && size != 2 && size != 4) ||
      addr + size > ARCH_DMEM_BYTES || (addr & (size - 1u)) != 0) {
    return -1;
  }

  cache->writes++;
  arch_u8 is_hit = 0;
  CacheLine *line = cache_lookup_or_fill(cache, addr, &is_hit);
  arch_u32 offset = addr & (cache->block_size - 1u);

  for (arch_u32 i = 0; i < size; i++) {
    arch_u8 b = (arch_u8)((val >> (8u * i)) & 0xFFu);
    line->data[offset + i] = b;
    if (cache->write_policy == CACHE_WRITE_THROUGH) {
      cache->mem[addr + i] = b;
    }
  }

  if (cache->write_policy == CACHE_WRITE_BACK) {
    line->dirty = 1;
  }

  if (latency_out) {
    *latency_out = is_hit ? cache->hit_latency : cache->miss_penalty;
  }
  return 0;
}

void
cache_flush_all(L1Cache *cache)
{
  if (!cache) return;
  for (arch_u32 s = 0; s < cache->num_sets; s++) {
    for (arch_u32 w = 0; w < cache->num_ways; w++) {
      CacheLine *line = &cache->sets[s][w];
      if (line->valid && line->dirty) {
        writeback_line(cache, s, line);
      }
    }
  }
}

void
cache_mem_write_word_direct(L1Cache *cache, arch_u32 addr, arch_u32 word)
{
  if (!cache || addr + 4 > ARCH_DMEM_BYTES) return;
  cache->mem[addr + 0] = (arch_u8)(word & 0xFFu);
  cache->mem[addr + 1] = (arch_u8)((word >> 8) & 0xFFu);
  cache->mem[addr + 2] = (arch_u8)((word >> 16) & 0xFFu);
  cache->mem[addr + 3] = (arch_u8)((word >> 24) & 0xFFu);
}

arch_u32
cache_mem_read_word_direct(const L1Cache *cache, arch_u32 addr)
{
  if (!cache || addr + 4 > ARCH_DMEM_BYTES) return 0;
  return ((arch_u32)cache->mem[addr + 0]) |
         ((arch_u32)cache->mem[addr + 1] << 8) |
         ((arch_u32)cache->mem[addr + 2] << 16) |
         ((arch_u32)cache->mem[addr + 3] << 24);
}

arch_u32
cache_hit_rate_x100(const L1Cache *cache)
{
  arch_u32 total = cache ? (cache->hits + cache->misses) : 0;
  if (total == 0) return 0;
  return (arch_u32)(((arch_u64)cache->hits * 10000u) / total);
}
