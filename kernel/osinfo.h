#ifndef KERNEL_OSINFO_H
#define KERNEL_OSINFO_H

/*
 * Live xv6-riscv Operating System telemetry snapshot
 * returned by the osinfo() system call (SYS_osinfo = 25).
 */
struct osinfo {
  int    os_modules;      /* Number of installed OS subsystem modules (10) */
  int    max_procs;       /* NPROC configured in xv6 */
  int    active_procs;    /* Number of non-UNUSED processes */
  int    runnable_procs;  /* Processes in RUNNABLE state */
  int    running_procs;   /* Processes in RUNNING state */
  int    sleeping_procs;  /* Processes in SLEEPING state */
  int    zombie_procs;    /* Processes in ZOMBIE state */
  int    open_files;      /* Active file table entries */
  int    max_files;       /* NFILE configured in xv6 */
  int    nbuf;            /* NBUF disk buffer cache slots */
  uint   ticks;           /* Kernel timer ticks since boot */
  uint64 ctx_switches;    /* Live kernel scheduler context switches */
  uint64 syscall_count;   /* Live system calls dispatched */
  uint64 bcache_hits;     /* Live buffer cache hits */
  uint64 bcache_misses;   /* Live buffer cache misses */
  uint64 free_pages;      /* Free 4KB physical pages in kalloc */
  uint64 total_mem_bytes; /* Total RAM size (PHYSTOP - KERNBASE) */
};

#endif /* KERNEL_OSINFO_H */
