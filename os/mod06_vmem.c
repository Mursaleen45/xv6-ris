#include "os/mod06_vmem.h"

os_s32
vmem_init(OsVMem *vm, os_u32 num_vpages, os_u32 num_frames,
          os_u32 tlb_size, PageReplPolicy policy)
{
  if (!vm || num_vpages == 0 || num_vpages > OS_VM_MAX_VPAGES ||
      num_frames == 0 || num_frames > OS_VM_MAX_FRAMES ||
      tlb_size > OS_VM_TLB_SIZE) {
    return OS_ERR_INVALID;
  }
  os_zero(vm, sizeof(*vm));
  vm->policy     = policy;
  vm->num_vpages = num_vpages;
  vm->num_frames = num_frames;
  vm->tlb_size   = tlb_size;

  /* Default all virtual pages to allocated RW so traces work immediately */
  for (os_u32 i = 0; i < num_vpages; i++) {
    vm->ptable[i].allocated = 1;
    vm->ptable[i].prot      = VM_PROT_RW;
  }
  return OS_OK;
}

os_s32
vmem_map_page(OsVMem *vm, os_u32 vpn, os_u8 prot)
{
  if (!vm || vpn >= vm->num_vpages) {
    return OS_ERR_INVALID;
  }
  vm->ptable[vpn].allocated = 1;
  vm->ptable[vpn].prot      = prot;
  /* Invalidate stale TLB entry for this vpn */
  for (os_u32 i = 0; i < vm->tlb_size; i++) {
    if (vm->tlb[i].valid && vm->tlb[i].vpn == vpn) {
      vm->tlb[i].valid = 0;
    }
  }
  return OS_OK;
}

void
vmem_tlb_flush(OsVMem *vm)
{
  if (!vm) {
    return;
  }
  for (os_u32 i = 0; i < vm->tlb_size; i++) {
    vm->tlb[i].valid = 0;
  }
  vm->tlb_flushes++;
}

static void
tlb_invalidate_vpn(OsVMem *vm, os_u32 vpn)
{
  for (os_u32 i = 0; i < vm->tlb_size; i++) {
    if (vm->tlb[i].valid && vm->tlb[i].vpn == vpn) {
      vm->tlb[i].valid = 0;
    }
  }
}

static void
tlb_insert(OsVMem *vm, os_u32 vpn, os_u32 pfn, os_u8 prot)
{
  if (vm->tlb_size == 0) {
    return;
  }
  os_u32 slot     = 0;
  os_u8  found    = 0;
  os_u32 min_tick = 0xFFFFFFFFu;

  for (os_u32 i = 0; i < vm->tlb_size; i++) {
    if (vm->tlb[i].valid && vm->tlb[i].vpn == vpn) {
      slot  = i;
      found = 1;
      break;
    }
    if (!vm->tlb[i].valid) {
      slot  = i;
      found = 1;
      break;
    }
    if (vm->tlb[i].last_used_tick < min_tick) {
      min_tick = vm->tlb[i].last_used_tick;
      slot     = i;
    }
  }
  (void)found;
  vm->tlb[slot].valid          = 1;
  vm->tlb[slot].vpn            = vpn;
  vm->tlb[slot].pfn            = pfn;
  vm->tlb[slot].prot           = prot;
  vm->tlb[slot].last_used_tick = vm->tick;
}

static os_u32
select_victim_frame(OsVMem *vm, const os_u32 *future_vpns,
                    os_u32 future_start, os_u32 future_count)
{
  /* 1. Prefer any free physical frame first */
  for (os_u32 f = 0; f < vm->num_frames; f++) {
    if (!vm->frames[f].occupied) {
      return f;
    }
  }

  /* 2. All frames occupied: apply replacement policy */
  os_u32 victim = 0;

  if (vm->policy == PAGE_REPL_FIFO) {
    os_u32 oldest = vm->frames[0].load_tick;
    for (os_u32 f = 1; f < vm->num_frames; f++) {
      if (vm->frames[f].load_tick < oldest) {
        oldest = vm->frames[f].load_tick;
        victim = f;
      }
    }
  } else if (vm->policy == PAGE_REPL_LRU) {
    os_u32 oldest = vm->frames[0].last_used_tick;
    for (os_u32 f = 1; f < vm->num_frames; f++) {
      if (vm->frames[f].last_used_tick < oldest) {
        oldest = vm->frames[f].last_used_tick;
        victim = f;
      }
    }
  } else if (vm->policy == PAGE_REPL_CLOCK) {
    for (;;) {
      os_u32 f   = vm->clock_hand;
      os_u32 vpn = vm->frames[f].vpn;
      vm->clock_hand = (vm->clock_hand + 1u) % vm->num_frames;
      if (vm->ptable[vpn].referenced == 0) {
        victim = f;
        break;
      }
      /* Give second chance */
      vm->ptable[vpn].referenced = 0;
    }
  } else {
    /* PAGE_REPL_OPTIMAL (Belady): evict page used furthest in the future */
    os_u32 farthest_use = 0;
    for (os_u32 f = 0; f < vm->num_frames; f++) {
      os_u32 vpn       = vm->frames[f].vpn;
      os_u32 next_use  = 0xFFFFFFFFu;
      if (future_vpns) {
        for (os_u32 k = future_start; k < future_count; k++) {
          if (future_vpns[k] == vpn) {
            next_use = k;
            break;
          }
        }
      }
      if (next_use == 0xFFFFFFFFu) {
        victim = f;
        break;
      }
      if (next_use > farthest_use) {
        farthest_use = next_use;
        victim       = f;
      }
    }
  }

  /* Evict old resident page from victim frame */
  os_u32 old_vpn = vm->frames[victim].vpn;
  if (vm->ptable[old_vpn].dirty) {
    vm->dirty_writebacks++;
  }
  vm->ptable[old_vpn].present    = 0;
  vm->ptable[old_vpn].dirty      = 0;
  vm->ptable[old_vpn].referenced = 0;
  vm->ptable[old_vpn].frame_num  = 0;
  tlb_invalidate_vpn(vm, old_vpn);
  vm->evictions++;
  return victim;
}

static os_s32
translate_internal(OsVMem *vm, os_u32 vaddr, os_u8 is_write,
                   const os_u32 *future_vpns, os_u32 future_start,
                   os_u32 future_count, os_u32 *paddr_out)
{
  if (!vm) {
    return OS_ERR_INVALID;
  }
  os_u32 vpn    = vaddr >> OS_VM_PAGE_SHIFT;
  os_u32 offset = vaddr & (OS_VM_PAGE_SIZE - 1u);
  if (vpn >= vm->num_vpages || !vm->ptable[vpn].allocated) {
    vm->prot_faults++;
    return OS_ERR_PERM;
  }

  vm->tick++;
  vm->accesses++;

  /* Permission check */
  os_u8 need = is_write ? VM_PROT_W : VM_PROT_R;
  if ((vm->ptable[vpn].prot & need) == 0) {
    vm->prot_faults++;
    return OS_ERR_PERM;
  }

  /* 1. TLB lookup */
  for (os_u32 i = 0; i < vm->tlb_size; i++) {
    if (vm->tlb[i].valid && vm->tlb[i].vpn == vpn) {
      os_u32 pfn = vm->tlb[i].pfn;
      vm->tlb_hits++;
      vm->page_hits++;
      vm->tlb[i].last_used_tick      = vm->tick;
      vm->frames[pfn].last_used_tick = vm->tick;
      vm->ptable[vpn].referenced     = 1;
      if (is_write) {
        vm->ptable[vpn].dirty = 1;
      }
      if (paddr_out) {
        *paddr_out = (pfn << OS_VM_PAGE_SHIFT) | offset;
      }
      return OS_OK;
    }
  }

  vm->tlb_misses++;

  /* 2. Page table walk */
  os_u32 pfn;
  if (vm->ptable[vpn].present) {
    vm->page_hits++;
    pfn = vm->ptable[vpn].frame_num;
  } else {
    /* Page fault: demand-load page into a physical frame */
    vm->page_faults++;
    pfn = select_victim_frame(vm, future_vpns, future_start, future_count);

    vm->frames[pfn].occupied       = 1;
    vm->frames[pfn].vpn            = vpn;
    vm->frames[pfn].load_tick      = vm->tick;
    vm->frames[pfn].last_used_tick = vm->tick;

    vm->ptable[vpn].present    = 1;
    vm->ptable[vpn].dirty      = 0;
    vm->ptable[vpn].referenced = 1;
    vm->ptable[vpn].frame_num  = pfn;
  }

  vm->frames[pfn].last_used_tick = vm->tick;
  vm->ptable[vpn].referenced     = 1;
  if (is_write) {
    vm->ptable[vpn].dirty = 1;
  }
  tlb_insert(vm, vpn, pfn, vm->ptable[vpn].prot);

  if (paddr_out) {
    *paddr_out = (pfn << OS_VM_PAGE_SHIFT) | offset;
  }
  return OS_OK;
}

os_s32
vmem_translate(OsVMem *vm, os_u32 vaddr, os_u8 is_write, os_u32 *paddr_out)
{
  return translate_internal(vm, vaddr, is_write, 0, 0, 0, paddr_out);
}

os_s32
vmem_run_trace(OsVMem *vm, const os_u32 *vpns,
               const os_u8 *is_writes, os_u32 count)
{
  if (!vm || !vpns) {
    return OS_ERR_INVALID;
  }
  for (os_u32 i = 0; i < count; i++) {
    os_u32 vaddr    = vpns[i] << OS_VM_PAGE_SHIFT;
    os_u8  is_write = is_writes ? is_writes[i] : 0;
    os_s32 rc       = translate_internal(vm, vaddr, is_write, vpns, i + 1u, count, 0);
    if (rc != OS_OK) {
      return rc;
    }
  }
  return OS_OK;
}

os_u32
vmem_tlb_hit_rate_x100(const OsVMem *vm)
{
  if (!vm) {
    return 0;
  }
  os_u32 total = vm->tlb_hits + vm->tlb_misses;
  if (total == 0) {
    return 0;
  }
  return (vm->tlb_hits * 10000u) / total;
}

os_u32
vmem_page_fault_rate_x100(const OsVMem *vm)
{
  if (!vm || vm->accesses == 0) {
    return 0;
  }
  return (vm->page_faults * 10000u) / vm->accesses;
}

const char *
vmem_policy_name(PageReplPolicy policy)
{
  switch (policy) {
  case PAGE_REPL_FIFO:    return "FIFO";
  case PAGE_REPL_LRU:     return "LRU";
  case PAGE_REPL_CLOCK:   return "Clock";
  case PAGE_REPL_OPTIMAL: return "Optimal";
  default:                return "Unknown";
  }
}
