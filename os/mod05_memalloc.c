#include "os/mod05_memalloc.h"

/* ================= Contiguous Memory Allocator ================= */

os_s32
mem_contig_init(OsContigAlloc *ca, os_u32 total_bytes, MemFitPolicy policy)
{
  if (!ca || total_bytes == 0) {
    return OS_ERR_INVALID;
  }
  os_zero(ca, sizeof(*ca));
  ca->policy              = policy;
  ca->total_bytes         = total_bytes;
  ca->block_count         = 1;
  ca->blocks[0].base      = 0;
  ca->blocks[0].size      = total_bytes;
  ca->blocks[0].is_free   = 1;
  ca->blocks[0].owner_pid = 0;
  ca->next_fit_idx        = 0;
  return OS_OK;
}

os_s32
mem_contig_alloc(OsContigAlloc *ca, os_s32 pid, os_u32 size, os_u32 *addr_out)
{
  if (!ca || size == 0 || !addr_out) {
    return OS_ERR_INVALID;
  }

  os_s32 chosen = -1;

  if (ca->policy == MEM_NEXT_FIT) {
    os_u32 start = (ca->block_count > 0) ? (ca->next_fit_idx % ca->block_count) : 0;
    for (os_u32 k = 0; k < ca->block_count; k++) {
      os_u32 i = (start + k) % ca->block_count;
      if (ca->blocks[i].is_free && ca->blocks[i].size >= size) {
        chosen = (os_s32)i;
        break;
      }
    }
  } else {
    for (os_u32 i = 0; i < ca->block_count; i++) {
      if (!ca->blocks[i].is_free || ca->blocks[i].size < size) {
        continue;
      }
      if (ca->policy == MEM_FIRST_FIT) {
        chosen = (os_s32)i;
        break;
      } else if (ca->policy == MEM_BEST_FIT) {
        if (chosen < 0 || ca->blocks[i].size < ca->blocks[chosen].size) {
          chosen = (os_s32)i;
        }
      } else if (ca->policy == MEM_WORST_FIT) {
        if (chosen < 0 || ca->blocks[i].size > ca->blocks[chosen].size) {
          chosen = (os_s32)i;
        }
      }
    }
  }

  if (chosen < 0) {
    ca->failed_allocs++;
    return OS_ERR_NOMEM;
  }

  os_u32 idx = (os_u32)chosen;
  os_u32 rem = ca->blocks[idx].size - size;

  if (rem > 0 && ca->block_count < OS_MAX_MEM_BLOCKS) {
    /* Split chosen free block: [allocated | remainder] */
    for (os_u32 j = ca->block_count; j > idx + 1u; j--) {
      ca->blocks[j] = ca->blocks[j - 1u];
    }
    ca->blocks[idx + 1u].base      = ca->blocks[idx].base + size;
    ca->blocks[idx + 1u].size      = rem;
    ca->blocks[idx + 1u].is_free   = 1;
    ca->blocks[idx + 1u].owner_pid = 0;
    ca->blocks[idx].size           = size;
    ca->block_count++;
    ca->splits++;
  }

  ca->blocks[idx].is_free   = 0;
  ca->blocks[idx].owner_pid = pid;
  ca->next_fit_idx          = (idx + 1u < ca->block_count) ? (idx + 1u) : 0;
  ca->alloc_calls++;
  *addr_out = ca->blocks[idx].base;
  return OS_OK;
}

static void
remove_block_at(OsContigAlloc *ca, os_u32 idx)
{
  for (os_u32 i = idx; i + 1u < ca->block_count; i++) {
    ca->blocks[i] = ca->blocks[i + 1u];
  }
  ca->block_count--;
  if (ca->next_fit_idx >= ca->block_count && ca->block_count > 0) {
    ca->next_fit_idx = 0;
  }
}

os_s32
mem_contig_free(OsContigAlloc *ca, os_u32 addr)
{
  if (!ca) {
    return OS_ERR_INVALID;
  }
  os_s32 found = -1;
  for (os_u32 i = 0; i < ca->block_count; i++) {
    if (!ca->blocks[i].is_free && ca->blocks[i].base == addr) {
      found = (os_s32)i;
      break;
    }
  }
  if (found < 0) {
    return OS_ERR_NOTFOUND;
  }

  os_u32 idx                = (os_u32)found;
  ca->blocks[idx].is_free   = 1;
  ca->blocks[idx].owner_pid = 0;
  ca->free_calls++;

  /* Coalesce with next block if free */
  if (idx + 1u < ca->block_count && ca->blocks[idx + 1u].is_free) {
    ca->blocks[idx].size += ca->blocks[idx + 1u].size;
    remove_block_at(ca, idx + 1u);
    ca->coalesces++;
  }

  /* Coalesce with previous block if free */
  if (idx > 0 && ca->blocks[idx - 1u].is_free) {
    ca->blocks[idx - 1u].size += ca->blocks[idx].size;
    remove_block_at(ca, idx);
    ca->coalesces++;
  }

  return OS_OK;
}

os_u32
mem_contig_compact(OsContigAlloc *ca)
{
  if (!ca) {
    return 0;
  }
  os_u32 write_idx  = 0;
  os_u32 cursor     = 0;
  os_u32 moved      = 0;

  for (os_u32 i = 0; i < ca->block_count; i++) {
    if (!ca->blocks[i].is_free) {
      if (ca->blocks[i].base != cursor) {
        moved++;
      }
      ca->blocks[write_idx]      = ca->blocks[i];
      ca->blocks[write_idx].base = cursor;
      cursor += ca->blocks[write_idx].size;
      write_idx++;
    }
  }

  if (cursor < ca->total_bytes) {
    ca->blocks[write_idx].base      = cursor;
    ca->blocks[write_idx].size      = ca->total_bytes - cursor;
    ca->blocks[write_idx].is_free   = 1;
    ca->blocks[write_idx].owner_pid = 0;
    write_idx++;
  }

  ca->block_count  = write_idx;
  ca->next_fit_idx = 0;
  ca->compactions++;
  return moved;
}

void
mem_contig_stats(const OsContigAlloc *ca, MemStats *out)
{
  if (!ca || !out) {
    return;
  }
  os_zero(out, sizeof(*out));
  out->total_bytes = ca->total_bytes;

  for (os_u32 i = 0; i < ca->block_count; i++) {
    if (ca->blocks[i].is_free) {
      out->free_bytes += ca->blocks[i].size;
      out->free_block_count++;
      if (ca->blocks[i].size > out->largest_free_block) {
        out->largest_free_block = ca->blocks[i].size;
      }
    } else {
      out->used_bytes += ca->blocks[i].size;
    }
  }

  if (out->free_bytes > 0) {
    os_u32 unusable = out->free_bytes - out->largest_free_block;
    out->ext_frag_x100 = (unusable * 10000u) / out->free_bytes;
  }
}

const char *
mem_fit_policy_name(MemFitPolicy policy)
{
  switch (policy) {
  case MEM_FIRST_FIT: return "First-Fit";
  case MEM_BEST_FIT:  return "Best-Fit";
  case MEM_WORST_FIT: return "Worst-Fit";
  case MEM_NEXT_FIT:  return "Next-Fit";
  default:            return "Unknown";
  }
}

/* ================= Binary Buddy Allocator ================= */

os_s32
buddy_init(OsBuddyAlloc *ba, os_u32 min_block_bytes, os_u32 max_order)
{
  if (!ba || min_block_bytes == 0 || max_order > OS_BUDDY_MAX_ORDER) {
    return OS_ERR_INVALID;
  }
  os_zero(ba, sizeof(*ba));
  ba->min_block_bytes = min_block_bytes;
  ba->max_order       = max_order;
  ba->total_bytes     = min_block_bytes * (1u << max_order);

  ba->block_state[0] = 1; /* Single FREE root block covering entire pool */
  ba->block_order[0] = (os_u8)max_order;
  return OS_OK;
}

os_s32
buddy_alloc(OsBuddyAlloc *ba, os_u32 size, os_u32 *addr_out)
{
  if (!ba || size == 0 || !addr_out) {
    return OS_ERR_INVALID;
  }
  if (size > ba->total_bytes) {
    ba->failed_allocs++;
    return OS_ERR_NOMEM;
  }

  /* Compute smallest order k such that (min_block_bytes << k) >= size */
  os_u32 need_order = 0;
  os_u32 blk_size   = ba->min_block_bytes;
  while (blk_size < size && need_order < ba->max_order) {
    blk_size <<= 1;
    need_order++;
  }
  if (blk_size < size) {
    ba->failed_allocs++;
    return OS_ERR_NOMEM;
  }

  /* Search for smallest free block of order >= need_order */
  os_u32 leaf_limit = 1u << ba->max_order;
  os_s32 chosen     = -1;
  for (os_u32 ord = need_order; ord <= ba->max_order; ord++) {
    os_u32 step = 1u << ord;
    for (os_u32 i = 0; i < leaf_limit; i += step) {
      if (ba->block_state[i] == 1 && ba->block_order[i] == ord) {
        chosen = (os_s32)i;
        break;
      }
    }
    if (chosen >= 0) {
      break;
    }
  }

  if (chosen < 0) {
    ba->failed_allocs++;
    return OS_ERR_NOMEM;
  }

  /* Split down to need_order */
  os_u32 idx = (os_u32)chosen;
  os_u32 cur = ba->block_order[idx];
  while (cur > need_order) {
    cur--;
    os_u32 buddy             = idx + (1u << cur);
    ba->block_order[idx]     = (os_u8)cur;
    ba->block_state[buddy]   = 1;
    ba->block_order[buddy]   = (os_u8)cur;
    ba->splits++;
  }

  ba->block_state[idx] = 2; /* ALLOCATED */
  ba->block_order[idx] = (os_u8)need_order;
  ba->req_bytes[idx]   = size;
  ba->alloc_calls++;
  ba->allocated_bytes += blk_size;
  ba->requested_bytes += size;

  *addr_out = idx * ba->min_block_bytes;
  return OS_OK;
}

os_s32
buddy_free(OsBuddyAlloc *ba, os_u32 addr)
{
  if (!ba || (addr % ba->min_block_bytes) != 0) {
    return OS_ERR_INVALID;
  }
  os_u32 leaf_limit = 1u << ba->max_order;
  os_u32 idx        = addr / ba->min_block_bytes;
  if (idx >= leaf_limit || ba->block_state[idx] != 2) {
    return OS_ERR_NOTFOUND;
  }

  os_u32 ord      = ba->block_order[idx];
  os_u32 blk_size = ba->min_block_bytes << ord;

  ba->allocated_bytes -= blk_size;
  ba->requested_bytes -= ba->req_bytes[idx];
  ba->req_bytes[idx]   = 0;
  ba->block_state[idx] = 1; /* FREE */
  ba->free_calls++;

  /* Recursively coalesce with XOR buddy while free and same order */
  while (ord < ba->max_order) {
    os_u32 buddy = idx ^ (1u << ord);
    if (buddy >= leaf_limit ||
        ba->block_state[buddy] != 1 ||
        ba->block_order[buddy] != ord) {
      break;
    }
    os_u32 merged = (idx < buddy) ? idx : buddy;
    os_u32 other  = (idx < buddy) ? buddy : idx;

    ba->block_state[other]  = 0;
    ba->block_order[other]  = 0;
    ord++;
    ba->block_state[merged] = 1;
    ba->block_order[merged] = (os_u8)ord;
    idx                     = merged;
    ba->merges++;
  }

  return OS_OK;
}

os_u32
buddy_internal_frag_bytes(const OsBuddyAlloc *ba)
{
  if (!ba || ba->allocated_bytes < ba->requested_bytes) {
    return 0;
  }
  return ba->allocated_bytes - ba->requested_bytes;
}

os_u32
buddy_free_blocks_at_order(const OsBuddyAlloc *ba, os_u32 order)
{
  if (!ba || order > ba->max_order) {
    return 0;
  }
  os_u32 leaf_limit = 1u << ba->max_order;
  os_u32 step       = 1u << order;
  os_u32 count      = 0;
  for (os_u32 i = 0; i < leaf_limit; i += step) {
    if (ba->block_state[i] == 1 && ba->block_order[i] == order) {
      count++;
    }
  }
  return count;
}
