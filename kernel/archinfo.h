#ifndef KERNEL_ARCHINFO_H
#define KERNEL_ARCHINFO_H

/*
 * Kernel-to-user RISC-V architecture & telemetry snapshot
 * returned by the archinfo() system call (SYS_archinfo = 24).
 */
struct archinfo {
  int    max_cpus;        /* NCPU configured in xv6 */
  int    hartid;          /* Current RISC-V hart ID executing this syscall */
  uint   ticks;           /* Kernel timer interrupts since boot */
  int    active_procs;    /* Number of non-UNUSED processes */
  uint64 free_pages;      /* Free 4KB physical pages in kalloc freelist */
  uint64 total_mem_bytes; /* Total RAM size (PHYSTOP - KERNBASE) */
  uint64 page_size;       /* PGSIZE (4096 bytes) */
  int    arch_modules;    /* Number of installed pipelined CPU modules (10) */
};

#endif /* KERNEL_ARCHINFO_H */
