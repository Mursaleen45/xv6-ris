# 10-Module Operating System Subsystem in `xv6-ris`

This project extends **`xv6-ris`** (`xv6-riscv`) with a complete, freestanding **10-module Operating System** subsystem alongside the existing 10-module Computer Architecture (`arch/`) subsystem, a new xv6 kernel telemetry system call (`osinfo`, `SYS_osinfo = 25`), live kernel instrumentation (`proc.c`, `syscall.c`, `bio.c`, `file.c`), three interactive xv6 shell commands (`osinfo`, `ossim`, `ostest`), and automated host + QEMU RISC-V testbenches.

## OS Subsystem Architecture Overview

```
+------------------------------------------------------------------------+
|                Module 10: Trap/Syscall & Protection / ACL              |
+------------------+----------------------------------+------------------+
                   | traps / syscalls / ACL audit     |
                   v                                  v
+-------------+    +-------------+    +-------------+    +-------------+
|  Module 01  |--->|  Module 02  |--->|  Module 03  |--->|  Module 04  |
| Process/PCB |    | CPU Sched   |    | Sync/Locks  |    | Deadlock    |
+------+------+    +-------------+    +------+------+    +-------------+
       |                                     |
       v                                     v
+-------------+    +-------------+    +-------------+    +-------------+
|  Module 05  |--->|  Module 06  |    |  Module 09  |    |  Module 07  |
| Mem Alloc   |    | VMem & TLB  |    | IPC (P/M/S) |    | File System |
+-------------+    +-------------+    +-------------+    +------+------+
                                                                |
                                                                v
                                                         +-------------+
                                                         |  Module 08  |
                                                         | Disk Sched  |
                                                         +-------------+
```

## The 10 Implemented Operating System Modules

| # | Module | Files | Key Features |
|---|--------|-------|--------------|
| 01 | **Process Management & PCB** | `os/mod01_process.[ch]` | 6-state lifecycle (`NEW/READY/RUNNING/BLOCKED/ZOMBIE/TERM`), `fork`, `exit`, orphan reparenting to PID 1, `wait` reaping |
| 02 | **CPU Scheduler** | `os/mod02_scheduler.[ch]` | FCFS, SJF, SRTF, Round-Robin, Preemptive Priority with Aging, and 3-level MLFQ with periodic boost & Gantt trace |
| 03 | **Synchronization Primitives** | `os/mod03_sync.[ch]` | Mutex (ownership, self-deadlock check, FIFO queue), Counting/Binary Semaphores, CondVar, Writer-Prefer RWLock, Bounded Producer-Consumer |
| 04 | **Deadlock Avoidance & Detection** | `os/mod04_deadlock.[ch]` | Banker's Algorithm (Safety Check + tentative request rollback) & Wait-For Graph 3-color DFS cycle detection + priority victim recovery |
| 05 | **Contiguous & Buddy Memory Allocator** | `os/mod05_memalloc.[ch]` | First-Fit / Best-Fit / Worst-Fit / Next-Fit with splitting, bidirectional coalescing, compaction + Power-of-2 Binary Buddy Allocator |
| 06 | **Virtual Memory, Paging & TLB** | `os/mod06_vmem.[ch]` | Page Table with R/W/X protection, Fully-Associative LRU TLB, dirty writebacks, FIFO (Belady's Anomaly), LRU, Clock, Optimal |
| 07 | **File System & Inode Manager** | `os/mod07_filesystem.[ch]` | Superblock, inode/block bitmaps, 6 direct + 1 single-indirect block pointers, hierarchical directories, hard links, deferred unlink reclamation |
| 08 | **Disk I/O Scheduler** | `os/mod08_disk_sched.[ch]` | FCFS, SSTF, SCAN (Elevator), C-SCAN, LOOK, and C-LOOK with exact seek distance, reversal, and head-movement tracking |
| 09 | **Inter-Process Communication (IPC)** | `os/mod09_ipc.[ch]` | Ring-buffer Pipes (EOF & broken-pipe), Priority & Typed Message Queues, Named Shared Memory (attach/detach, RO protection, refcounted unlink) |
| 10 | **Trap/Syscall & Protection/ACL** | `os/mod10_trap_protect.[ch]` | 32-vector Trap/IRQ/Syscall table, IRQ masking, Ring 0/3 privilege gates, ACL with explicit deny-beats-allow, circular audit log |

## xv6 Kernel & Userland Integration

- **New System Call**: `SYS_osinfo (25)` (`kernel/osinfo.h`, `kernel/sysproc.c`, `kernel/proc.c`, `kernel/syscall.c`, `kernel/bio.c`, `kernel/file.c`) exposes live xv6 process state breakdown, real scheduler context switches, total dispatched syscalls, open file descriptors, buffer cache hits/misses, and physical memory telemetry.
- **New xv6 Shell Commands**:
  - `osinfo` — Displays live xv6 kernel OS telemetry + the 10-module OS inventory.
  - `ossim <sched | sync | deadlock | mem | vmem | fs | disk | ipc | trap | integrated | all>` — Runs OS subsystem simulations and side-by-side algorithm benchmarks inside xv6.
  - `ostest` — Runs the complete 10-module OS unit + integration testbench suite inside xv6.

## How to Build & Run Tests (in WSL / Linux)

```bash
# 1. Run native host C testbenches for both OS and Arch 10-module suites
make os-test
make arch-test

# 2. Build xv6-riscv kernel and filesystem image (includes osinfo, ossim, ostest)
make fs.img kernel/kernel

# 3. Run automated end-to-end verification inside QEMU RISC-V
python3 test-os.py
python3 test-arch.py

# 4. Boot xv6 interactively in QEMU
make qemu
# Inside xv6 shell:
$ osinfo
$ ostest
$ ossim all
```
