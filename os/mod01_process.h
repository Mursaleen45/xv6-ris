#ifndef OS_MOD01_PROCESS_H
#define OS_MOD01_PROCESS_H

#include "os/os_types.h"

/*
 * Module 01: Process Management & Process Control Block (PCB)
 * Implements the 6-state OS process lifecycle (NEW -> READY -> RUNNING ->
 * BLOCKED -> ZOMBIE -> TERMINATED), fork, exit, orphan reparenting, and wait.
 */

typedef enum {
  PROC_UNUSED     = 0,
  PROC_NEW        = 1,
  PROC_READY      = 2,
  PROC_RUNNING    = 3,
  PROC_BLOCKED    = 4,
  PROC_ZOMBIE     = 5,
  PROC_TERMINATED = 6
} OsProcState;

typedef struct {
  os_s32      pid;
  os_s32      ppid;
  os_u32      uid;
  char        name[OS_NAME_LEN];
  OsProcState state;

  /* Scheduling attributes */
  os_u32 priority;       /* Effective priority (0 = highest .. 7 = lowest) */
  os_u32 base_priority;  /* Original priority before aging */
  os_u32 arrival_time;
  os_u32 burst_time;
  os_u32 remaining_time;

  /* Accounting timestamps & metrics */
  os_u8  started;
  os_u32 start_time;
  os_u32 finish_time;
  os_u32 waiting_time;
  os_u32 turnaround_time;
  os_u32 response_time;
  os_u32 context_switches;

  /* MLFQ & aging state */
  os_u32 mlfq_level;
  os_u32 slice_used;
  os_u32 age_ticks;

  /* Synchronization & exit metadata */
  os_u32 wait_channel;
  os_s32 exit_code;

  /* Associated memory allocation bookkeeping */
  os_u32 mem_base;
  os_u32 mem_size;
} OsPCB;

typedef struct {
  OsPCB  procs[OS_MAX_PROCS];
  os_s32 next_pid;

  /* Lifecycle telemetry */
  os_u32 total_created;
  os_u32 total_forked;
  os_u32 total_exited;
  os_u32 total_reaped;
  os_u32 total_context_switches;
  os_u32 total_blocks;
  os_u32 total_wakeups;
  os_u32 orphans_reparented;
} OsProcTable;

void        proc_table_init(OsProcTable *pt);
os_s32      proc_create(OsProcTable *pt, const char *name, os_s32 ppid,
                        os_u32 arrival, os_u32 burst, os_u32 priority);
os_s32      proc_fork(OsProcTable *pt, os_s32 parent_pid, const char *child_name);
OsPCB      *proc_find(OsProcTable *pt, os_s32 pid);
const OsPCB *proc_find_const(const OsProcTable *pt, os_s32 pid);
os_s32      proc_admit(OsProcTable *pt, os_s32 pid);
os_s32      proc_dispatch(OsProcTable *pt, os_s32 pid, os_u32 now);
os_s32      proc_preempt(OsProcTable *pt, os_s32 pid);
os_s32      proc_block(OsProcTable *pt, os_s32 pid, os_u32 channel);
os_u32      proc_wakeup(OsProcTable *pt, os_u32 channel);
os_s32      proc_exit(OsProcTable *pt, os_s32 pid, os_s32 exit_code, os_u32 now);
os_s32      proc_wait(OsProcTable *pt, os_s32 parent_pid,
                      os_s32 *child_pid_out, os_s32 *exit_code_out);
os_u32      proc_count_by_state(const OsProcTable *pt, OsProcState state);
os_u32      proc_count_active(const OsProcTable *pt);
const char *proc_state_name(OsProcState state);

#endif /* OS_MOD01_PROCESS_H */
