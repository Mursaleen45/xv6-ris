#ifndef OS_MOD02_SCHEDULER_H
#define OS_MOD02_SCHEDULER_H

#include "os/os_types.h"
#include "os/mod01_process.h"

/*
 * Module 02: CPU Scheduler
 * Supports 6 classic OS scheduling algorithms:
 *   1. FCFS     (First-Come, First-Served - non-preemptive)
 *   2. SJF      (Shortest Job First - non-preemptive)
 *   3. SRTF     (Shortest Remaining Time First - preemptive)
 *   4. RR       (Round-Robin with configurable time quantum)
 *   5. PRIORITY (Preemptive priority with starvation-preventing aging)
 *   6. MLFQ     (3-level Multi-Level Feedback Queue with periodic priority boost)
 */

typedef enum {
  SCHED_FCFS     = 0,
  SCHED_SJF      = 1,
  SCHED_SRTF     = 2,
  SCHED_RR       = 3,
  SCHED_PRIORITY = 4,
  SCHED_MLFQ     = 5
} SchedPolicy;

typedef struct {
  os_u32 tick;
  os_s32 pid; /* 0 = IDLE */
} SchedTraceEntry;

typedef struct {
  os_u32 completed_procs;
  os_u32 total_ticks;
  os_u32 busy_ticks;
  os_u32 idle_ticks;
  os_u32 context_switches;
  os_u32 aging_boosts;
  os_u32 avg_wait_x100;
  os_u32 avg_turnaround_x100;
  os_u32 avg_response_x100;
  os_u32 cpu_util_x100;
} SchedMetrics;

typedef struct {
  SchedPolicy policy;
  os_u32      quantum;
  os_u32      aging_interval;
  os_u32      mlfq_quantums[OS_MLFQ_LEVELS];
  os_u32      mlfq_boost_interval;

  os_u32      now;
  os_s32      current_pid;
  os_u32      busy_ticks;
  os_u32      idle_ticks;
  os_u32      aging_boosts;
  os_u32      preemptions;

  /* Circular ready queue for FIFO / RR / MLFQ ordering */
  os_s32      rr_queue[OS_MAX_PROCS];
  os_u32      rr_head;
  os_u32      rr_tail;
  os_u32      rr_count;

  /* Compact Gantt chart trace */
  SchedTraceEntry trace[OS_SCHED_TRACE_MAX];
  os_u32          trace_len;
} OsScheduler;

void        sched_init(OsScheduler *sc, SchedPolicy policy,
                       os_u32 quantum, os_u32 aging_interval);
os_s32      sched_tick(OsScheduler *sc, OsProcTable *pt);
os_u32      sched_run_all(OsScheduler *sc, OsProcTable *pt, os_u32 max_ticks);
void        sched_compute_metrics(const OsScheduler *sc, const OsProcTable *pt,
                                  SchedMetrics *out);
const char *sched_policy_name(SchedPolicy policy);

#endif /* OS_MOD02_SCHEDULER_H */
