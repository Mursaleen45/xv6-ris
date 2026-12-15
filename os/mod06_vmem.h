#ifndef OS_MOD06_VMEM_H
#define OS_MOD06_VMEM_H

#include "os/os_types.h"

/*
 * Module 06: Virtual Memory, Paging, TLB & Page Replacement
 * Implements:
 *   - Virtual-to-Physical Page Table translation with R/W/X protection bits
 *   - Fully-associative LRU Translation Lookaside Buffer (TLB)
 *   - Demand paging & Page Fault handling with dirty-page writeback tracking
 *   - 4 Page Replacement algorithms: FIFO, LRU, Clock (Second-Chance), Optimal
 */

#define VM_PROT_R  0x01u
#define VM_PROT_W  0x02u
#define VM_PROT_X  0x04u
#define VM_PROT_RW (VM_PROT_R | VM_PROT_W)
#define VM_PROT_ALL (VM_PROT_R | VM_PROT_W | VM_PROT_X)

typedef enum {
  PAGE_REPL_FIFO    = 0,
  PAGE_REPL_LRU     = 1,
  PAGE_REPL_CLOCK   = 2,
  PAGE_REPL_OPTIMAL = 3
} PageReplPolicy;

typedef struct {
  os_u8  allocated;  /* Virtual page mapped in address space */
  os_u8  present;    /* Resident in a physical frame */
  os_u8  dirty;      /* Modified since load */
  os_u8  referenced; /* Accessed recently (used by Clock algorithm) */
  os_u8  prot;       /* VM_PROT_R | VM_PROT_W | VM_PROT_X */
  os_u32 frame_num;  /* Physical Frame Number (PFN) when present */
} OsPTE;

typedef struct {
  os_u8  occupied;
  os_u32 vpn;
  os_u32 load_tick;
  os_u32 last_used_tick;
} OsFrame;

typedef struct {
  os_u8  valid;
  os_u32 vpn;
  os_u32 pfn;
  os_u8  prot;
  os_u32 last_used_tick;
} OsTlbEntry;

typedef struct {
  PageReplPolicy policy;
  os_u32         num_vpages;
  os_u32         num_frames;
  os_u32         tlb_size;
  os_u32         clock_hand;
  os_u32         tick;

  OsPTE      ptable[OS_VM_MAX_VPAGES];
  OsFrame    frames[OS_VM_MAX_FRAMES];
  OsTlbEntry tlb[OS_VM_TLB_SIZE];

  /* Telemetry */
  os_u32 accesses;
  os_u32 tlb_hits;
  os_u32 tlb_misses;
  os_u32 page_hits;
  os_u32 page_faults;
  os_u32 evictions;
  os_u32 dirty_writebacks;
  os_u32 prot_faults;
  os_u32 tlb_flushes;
} OsVMem;

os_s32      vmem_init(OsVMem *vm, os_u32 num_vpages, os_u32 num_frames,
                      os_u32 tlb_size, PageReplPolicy policy);
os_s32      vmem_map_page(OsVMem *vm, os_u32 vpn, os_u8 prot);
void        vmem_tlb_flush(OsVMem *vm);
os_s32      vmem_translate(OsVMem *vm, os_u32 vaddr, os_u8 is_write,
                           os_u32 *paddr_out);
os_s32      vmem_run_trace(OsVMem *vm, const os_u32 *vpns,
                           const os_u8 *is_writes, os_u32 count);
os_u32      vmem_tlb_hit_rate_x100(const OsVMem *vm);
os_u32      vmem_page_fault_rate_x100(const OsVMem *vm);
const char *vmem_policy_name(PageReplPolicy policy);

#endif /* OS_MOD06_VMEM_H */
