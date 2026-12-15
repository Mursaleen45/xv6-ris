#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/osinfo.h"
#include "user/user.h"

static void
print_pct_x100(uint64 val_x100)
{
  uint64 whole = val_x100 / 100;
  uint64 frac  = val_x100 % 100;
  if (frac < 10) {
    printf("%lu.0%lu", whole, frac);
  } else {
    printf("%lu.%lu", whole, frac);
  }
}

int
main(int argc, char *argv[])
{
  struct osinfo info;

  if (osinfo(&info) < 0) {
    printf("osinfo: osinfo syscall failed\n");
    exit(1);
  }

  uint64 free_kb   = (info.free_pages * 4096) / 1024;
  uint64 total_mb  = info.total_mem_bytes / (1024 * 1024);
  uint64 bc_total  = info.bcache_hits + info.bcache_misses;
  uint64 bc_rate   = (bc_total > 0) ? ((info.bcache_hits * 10000) / bc_total) : 0;

  printf("============================================================\n");
  printf("  xv6-riscv Operating System & 10-Module Kernel Telemetry\n");
  printf("============================================================\n");
  printf("  Process Table     : %d / %d active (Run=%d Rdy=%d Slp=%d Zmb=%d)\n",
         info.active_procs, info.max_procs, info.running_procs,
         info.runnable_procs, info.sleeping_procs, info.zombie_procs);
  printf("  Scheduler Switches: %lu context switches  (Ticks: %u)\n",
         info.ctx_switches, info.ticks);
  printf("  Syscalls Handled  : %lu total system calls\n", info.syscall_count);
  printf("  Open File Table   : %d / %d open files\n",
         info.open_files, info.max_files);
  printf("  Buffer Cache      : %d slots | Hits=%lu Misses=%lu (",
         info.nbuf, info.bcache_hits, info.bcache_misses);
  print_pct_x100(bc_rate);
  printf("%% hit)\n");
  printf("  Physical Memory   : %lu MB RAM | %lu free pages (%lu KB free)\n",
         total_mb, info.free_pages, free_kb);
  printf("------------------------------------------------------------\n");
  printf("  Installed Operating System Modules: %d\n", info.os_modules);
  printf("   01. Process & PCB    - 6-State Lifecycle, Fork, Exit, Wait, Reparent\n");
  printf("   02. CPU Scheduler    - FCFS, SJF, SRTF, RR, Priority+Aging, MLFQ\n");
  printf("   03. Synchronization  - Mutex, Semaphore, CondVar, RWLock, Prod-Cons\n");
  printf("   04. Deadlock Control - Banker's Algorithm & Wait-For Graph Recovery\n");
  printf("   05. Memory Allocator - First/Best/Worst/Next Fit + Buddy Allocator\n");
  printf("   06. Virtual Memory   - Page Table, LRU TLB, FIFO/LRU/Clock/Optimal\n");
  printf("   07. File System      - Superblock, Bitmaps, Direct/Indirect Inodes\n");
  printf("   08. Disk Scheduler   - FCFS, SSTF, SCAN, C-SCAN, LOOK, C-LOOK\n");
  printf("   09. IPC Subsystem    - Pipes, Priority Msg Queues, Shared Memory\n");
  printf("   10. Trap & Security  - Vector Table, IRQ Mask, Rings 0/3, ACL Audit\n");
  printf("============================================================\n");
  printf("  Try: 'ossim all', 'ossim sched', 'ossim integrated', or 'ostest'\n");

  exit(0);
}
