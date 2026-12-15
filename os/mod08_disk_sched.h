#ifndef OS_MOD08_DISK_SCHED_H
#define OS_MOD08_DISK_SCHED_H

#include "os/os_types.h"

/*
 * Module 08: Disk I/O Scheduler
 * Implements 6 classic OS disk arm scheduling algorithms:
 *   - FCFS   (First-Come, First-Served)
 *   - SSTF   (Shortest Seek Time First)
 *   - SCAN   (Elevator - sweeps to cylinder boundary then reverses)
 *   - C-SCAN (Circular SCAN - sweeps one way, wraps end-to-end)
 *   - LOOK   (Reverses at furthest pending request without touching edge)
 *   - C-LOOK (Wraps directly from furthest request to lowest/highest request)
 */

typedef enum {
  DISK_FCFS  = 0,
  DISK_SSTF  = 1,
  DISK_SCAN  = 2,
  DISK_CSCAN = 3,
  DISK_LOOK  = 4,
  DISK_CLOOK = 5
} DiskSchedAlgo;

typedef struct {
  DiskSchedAlgo algo;
  os_u32        max_cylinders;
  os_u32        initial_head;
  os_s32        initial_dir; /* +1 = ascending cylinders, -1 = descending */

  os_u32        order[OS_DISK_MAX_REQS];
  os_u32        serviced_count;
  os_u32        total_seek;
  os_u32        avg_seek_x100;
  os_u32        max_single_seek;
  os_u32        direction_reversals;
  os_u32        final_head;
} DiskSchedResult;

os_s32      disk_schedule(DiskSchedAlgo algo, os_u32 max_cylinders,
                          os_u32 initial_head, os_s32 initial_dir,
                          const os_u32 *requests, os_u32 count,
                          DiskSchedResult *out);
const char *disk_algo_name(DiskSchedAlgo algo);

#endif /* OS_MOD08_DISK_SCHED_H */
