#ifndef OS_SYSTEM_H
#define OS_SYSTEM_H

#include "os/os_types.h"
#include "os/mod01_process.h"
#include "os/mod02_scheduler.h"
#include "os/mod03_sync.h"
#include "os/mod04_deadlock.h"
#include "os/mod05_memalloc.h"
#include "os/mod06_vmem.h"
#include "os/mod07_filesystem.h"
#include "os/mod08_disk_sched.h"
#include "os/mod09_ipc.h"
#include "os/mod10_trap_protect.h"

/*
 * Unified 10-Module Operating System Simulation Engine
 * Wires all 10 OS modules together into a single cohesive kernel model
 * so workloads can exercise process lifecycle, scheduling, synchronization,
 * deadlock control, memory allocation, virtual memory, filesystem, disk I/O,
 * IPC, and trap/ACL protection end-to-end.
 */

typedef struct {
  OsProcTable    procs;        /* Module 01: Process Management & PCB */
  OsScheduler    sched;        /* Module 02: CPU Scheduler */
  OsMutex        sys_mutex;    /* Module 03: Synchronization */
  OsSemaphore    sys_sem;
  OsRWLock       sys_rwlock;
  OsBoundedBuf   sys_bbuf;
  OsBanker       banker;       /* Module 04: Deadlock Avoidance & Detection */
  OsWaitForGraph wfg;
  OsContigAlloc  mem_contig;   /* Module 05: Contiguous & Buddy Allocator */
  OsBuddyAlloc   mem_buddy;
  OsVMem         vmem;         /* Module 06: Virtual Memory, Paging & TLB */
  OsFileSystem   fs;           /* Module 07: File System & Inode Manager */
  DiskSchedResult last_disk;   /* Module 08: Disk I/O Scheduler */
  OsIpcManager   ipc;          /* Module 09: IPC (Pipes, MsgQ, Shared Mem) */
  OsTrapProtect  trap_sec;     /* Module 10: Trap/Syscall & Protection/ACL */

  os_u32         timer_irqs;
  os_u8          booted;
} OsSystem;

typedef struct {
  os_u32 procs_completed;
  os_u32 sched_ticks;
  os_u32 bbuf_items_transferred;
  os_u32 banker_safe_grants;
  os_u32 banker_unsafe_denials;
  os_u32 wfg_deadlocks_recovered;
  os_u32 contig_ext_frag_x100;
  os_u32 buddy_merges;
  os_u32 vm_page_faults;
  os_u32 vm_tlb_hit_rate_x100;
  os_u32 fs_bytes_verified;
  os_u32 disk_sstf_seek;
  os_u32 ipc_bytes_and_msgs;
  os_u32 traps_handled;
  os_u32 acl_denials_enforced;
} OsIntegratedReport;

void   os_system_init(OsSystem *sys);
os_s32 os_system_run_integrated(OsSystem *sys, OsIntegratedReport *report);

#endif /* OS_SYSTEM_H */
