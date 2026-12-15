#include "os/mod02_scheduler.h"

void
sched_init(OsScheduler *sc, SchedPolicy policy,
           os_u32 quantum, os_u32 aging_interval)
{
  if (!sc) {
    return;
  }
  os_zero(sc, sizeof(*sc));
  sc->policy              = policy;
  sc->quantum             = (quantum == 0) ? 2u : quantum;
  sc->aging_interval      = (aging_interval == 0) ? 8u : aging_interval;
  sc->mlfq_quantums[0]    = 2u;
  sc->mlfq_quantums[1]    = 4u;
  sc->mlfq_quantums[2]    = 8u;
  sc->mlfq_boost_interval = 20u;
  sc->current_pid         = 0;
}

static os_u8
rr_contains(const OsScheduler *sc, os_s32 pid)
{
  for (os_u32 i = 0; i < sc->rr_count; i++) {
    os_u32 idx = (sc->rr_head + i) % OS_MAX_PROCS;
    if (sc->rr_queue[idx] == pid) {
      return 1;
    }
  }
  return 0;
}

static void
rr_enqueue(OsScheduler *sc, os_s32 pid)
{
  if (pid <= 0 || sc->rr_count >= OS_MAX_PROCS || rr_contains(sc, pid)) {
    return;
  }
  sc->rr_queue[sc->rr_tail] = pid;
  sc->rr_tail               = (sc->rr_tail + 1u) % OS_MAX_PROCS;
  sc->rr_count++;
}

static os_s32
rr_dequeue(OsScheduler *sc)
{
  if (sc->rr_count == 0) {
    return 0;
  }
  os_s32 pid  = sc->rr_queue[sc->rr_head];
  sc->rr_head = (sc->rr_head + 1u) % OS_MAX_PROCS;
  sc->rr_count--;
  return pid;
}

static void
admit_arrivals(OsScheduler *sc, OsProcTable *pt)
{
  for (os_u32 i = 0; i < OS_MAX_PROCS; i++) {
    OsPCB *p = &pt->procs[i];
    if (p->state == PROC_NEW && p->arrival_time <= sc->now) {
      proc_admit(pt, p->pid);
      p->mlfq_level = 0;
      rr_enqueue(sc, p->pid);
    } else if (p->state == PROC_READY && !rr_contains(sc, p->pid)) {
      rr_enqueue(sc, p->pid);
    }
  }
}

static OsPCB *
pick_next_proc(OsScheduler *sc, OsProcTable *pt)
{
  OsPCB *best = 0;

  if (sc->policy == SCHED_RR) {
    while (sc->rr_count > 0) {
      os_s32 pid = rr_dequeue(sc);
      OsPCB *p   = proc_find(pt, pid);
      if (p && p->state == PROC_READY) {
        return p;
      }
    }
    return 0;
  }

  if (sc->policy == SCHED_MLFQ) {
    for (os_u32 lvl = 0; lvl < OS_MLFQ_LEVELS; lvl++) {
      for (os_u32 k = 0; k < sc->rr_count; k++) {
        os_u32 idx = (sc->rr_head + k) % OS_MAX_PROCS;
        OsPCB *p   = proc_find(pt, sc->rr_queue[idx]);
        if (p && p->state == PROC_READY && p->mlfq_level == lvl) {
          /* Remove chosen element while preserving FIFO order */
          for (os_u32 m = k; m + 1u < sc->rr_count; m++) {
            os_u32 cur  = (sc->rr_head + m) % OS_MAX_PROCS;
            os_u32 next = (sc->rr_head + m + 1u) % OS_MAX_PROCS;
            sc->rr_queue[cur] = sc->rr_queue[next];
          }
          sc->rr_count--;
          sc->rr_tail = (sc->rr_head + sc->rr_count) % OS_MAX_PROCS;
          return p;
        }
      }
    }
    return 0;
  }

  for (os_u32 i = 0; i < OS_MAX_PROCS; i++) {
    OsPCB *p = &pt->procs[i];
    if (p->state != PROC_READY) {
      continue;
    }
    if (!best) {
      best = p;
      continue;
    }
    switch (sc->policy) {
    case SCHED_FCFS:
      if (p->arrival_time < best->arrival_time ||
          (p->arrival_time == best->arrival_time && p->pid < best->pid)) {
        best = p;
      }
      break;
    case SCHED_SJF:
      if (p->burst_time < best->burst_time ||
          (p->burst_time == best->burst_time && p->arrival_time < best->arrival_time) ||
          (p->burst_time == best->burst_time && p->arrival_time == best->arrival_time &&
           p->pid < best->pid)) {
        best = p;
      }
      break;
    case SCHED_SRTF:
      if (p->remaining_time < best->remaining_time ||
          (p->remaining_time == best->remaining_time && p->arrival_time < best->arrival_time) ||
          (p->remaining_time == best->remaining_time && p->arrival_time == best->arrival_time &&
           p->pid < best->pid)) {
        best = p;
      }
      break;
    case SCHED_PRIORITY:
      if (p->priority < best->priority ||
          (p->priority == best->priority && p->arrival_time < best->arrival_time) ||
          (p->priority == best->priority && p->arrival_time == best->arrival_time &&
           p->pid < best->pid)) {
        best = p;
      }
      break;
    default:
      break;
    }
  }
  return best;
}

static os_u8
should_preempt(const OsScheduler *sc, const OsPCB *cur, const OsProcTable *pt)
{
  if (!cur) {
    return 0;
  }
  if (sc->policy == SCHED_SRTF) {
    for (os_u32 i = 0; i < OS_MAX_PROCS; i++) {
      const OsPCB *p = &pt->procs[i];
      if (p->state == PROC_READY && p->remaining_time < cur->remaining_time) {
        return 1;
      }
    }
  } else if (sc->policy == SCHED_PRIORITY) {
    for (os_u32 i = 0; i < OS_MAX_PROCS; i++) {
      const OsPCB *p = &pt->procs[i];
      if (p->state == PROC_READY && p->priority < cur->priority) {
        return 1;
      }
    }
  } else if (sc->policy == SCHED_MLFQ) {
    for (os_u32 i = 0; i < OS_MAX_PROCS; i++) {
      const OsPCB *p = &pt->procs[i];
      if (p->state == PROC_READY && p->mlfq_level < cur->mlfq_level) {
        return 1;
      }
    }
  }
  return 0;
}

os_s32
sched_tick(OsScheduler *sc, OsProcTable *pt)
{
  if (!sc || !pt) {
    return OS_ERR_INVALID;
  }

  /* 1. Admit newly arrived jobs at tick sc->now */
  admit_arrivals(sc, pt);

  /* 2. Periodic MLFQ priority boost to prevent starvation */
  if (sc->policy == SCHED_MLFQ && sc->now > 0 &&
      (sc->now % sc->mlfq_boost_interval) == 0) {
    for (os_u32 i = 0; i < OS_MAX_PROCS; i++) {
      OsPCB *p = &pt->procs[i];
      if (p->state == PROC_READY || p->state == PROC_RUNNING) {
        if (p->mlfq_level > 0) {
          p->mlfq_level = 0;
          sc->aging_boosts++;
        }
      }
    }
  }

  /* 3. Check if current running process must be preempted */
  OsPCB *cur = (sc->current_pid > 0) ? proc_find(pt, sc->current_pid) : 0;
  if (cur && cur->state != PROC_RUNNING) {
    sc->current_pid = 0;
    cur             = 0;
  }
  if (cur && should_preempt(sc, cur, pt)) {
    proc_preempt(pt, cur->pid);
    rr_enqueue(sc, cur->pid);
    sc->preemptions++;
    sc->current_pid = 0;
    cur             = 0;
  }

  /* 4. Dispatch next ready process if CPU is free */
  if (!cur) {
    OsPCB *next = pick_next_proc(sc, pt);
    if (next) {
      proc_dispatch(pt, next->pid, sc->now);
      sc->current_pid = next->pid;
      cur             = next;
    }
  }

  /* 5. Record Gantt trace entry for this tick */
  if (sc->trace_len < OS_SCHED_TRACE_MAX) {
    sc->trace[sc->trace_len].tick = sc->now;
    sc->trace[sc->trace_len].pid  = cur ? cur->pid : 0;
    sc->trace_len++;
  }

  /* 6. Update waiting times & aging for READY processes */
  for (os_u32 i = 0; i < OS_MAX_PROCS; i++) {
    OsPCB *p = &pt->procs[i];
    if (p->state == PROC_READY) {
      p->waiting_time++;
      if (sc->policy == SCHED_PRIORITY && sc->aging_interval > 0) {
        p->age_ticks++;
        if (p->age_ticks >= sc->aging_interval && p->priority > 0) {
          p->priority--;
          p->age_ticks = 0;
          sc->aging_boosts++;
        }
      }
    }
  }

  /* 7. Execute 1 tick of the running process (or record idle tick) */
  os_s32 ran_pid = 0;
  sc->now++;

  if (cur) {
    ran_pid = cur->pid;
    sc->busy_ticks++;
    if (cur->remaining_time > 0) {
      cur->remaining_time--;
    }
    cur->slice_used++;

    if (cur->remaining_time == 0) {
      proc_exit(pt, cur->pid, 0, sc->now);
      sc->current_pid = 0;
    } else if (sc->policy == SCHED_RR && cur->slice_used >= sc->quantum) {
      proc_preempt(pt, cur->pid);
      rr_enqueue(sc, cur->pid);
      sc->preemptions++;
      sc->current_pid = 0;
    } else if (sc->policy == SCHED_MLFQ) {
      os_u32 lvl = (cur->mlfq_level < OS_MLFQ_LEVELS) ? cur->mlfq_level
                                                      : (OS_MLFQ_LEVELS - 1u);
      if (cur->slice_used >= sc->mlfq_quantums[lvl]) {
        if (cur->mlfq_level + 1u < OS_MLFQ_LEVELS) {
          cur->mlfq_level++;
        }
        proc_preempt(pt, cur->pid);
        rr_enqueue(sc, cur->pid);
        sc->preemptions++;
        sc->current_pid = 0;
      }
    }
  } else {
    sc->idle_ticks++;
  }

  return ran_pid;
}

static os_u8
has_unfinished_procs(const OsProcTable *pt)
{
  for (os_u32 i = 0; i < OS_MAX_PROCS; i++) {
    OsProcState st = pt->procs[i].state;
    if (st == PROC_NEW || st == PROC_READY ||
        st == PROC_RUNNING || st == PROC_BLOCKED) {
      return 1;
    }
  }
  return 0;
}

os_u32
sched_run_all(OsScheduler *sc, OsProcTable *pt, os_u32 max_ticks)
{
  if (!sc || !pt) {
    return 0;
  }
  os_u32 steps = 0;
  while (steps < max_ticks && has_unfinished_procs(pt)) {
    sched_tick(sc, pt);
    steps++;
  }
  return steps;
}

void
sched_compute_metrics(const OsScheduler *sc, const OsProcTable *pt,
                      SchedMetrics *out)
{
  if (!sc || !pt || !out) {
    return;
  }
  os_zero(out, sizeof(*out));
  os_u32 sum_wait = 0;
  os_u32 sum_tat  = 0;
  os_u32 sum_resp = 0;
  os_u32 done     = 0;

  for (os_u32 i = 0; i < OS_MAX_PROCS; i++) {
    const OsPCB *p = &pt->procs[i];
    if (p->state == PROC_ZOMBIE || p->state == PROC_TERMINATED) {
      sum_wait += p->waiting_time;
      sum_tat  += p->turnaround_time;
      sum_resp += p->response_time;
      done++;
    }
  }

  out->completed_procs  = done;
  out->total_ticks      = sc->now;
  out->busy_ticks       = sc->busy_ticks;
  out->idle_ticks       = sc->idle_ticks;
  out->context_switches = pt->total_context_switches;
  out->aging_boosts     = sc->aging_boosts;

  if (done > 0) {
    out->avg_wait_x100       = (sum_wait * 100u) / done;
    out->avg_turnaround_x100 = (sum_tat * 100u) / done;
    out->avg_response_x100   = (sum_resp * 100u) / done;
  }
  if (sc->now > 0) {
    out->cpu_util_x100 = (sc->busy_ticks * 10000u) / sc->now;
  }
}

const char *
sched_policy_name(SchedPolicy policy)
{
  switch (policy) {
  case SCHED_FCFS:     return "FCFS";
  case SCHED_SJF:      return "SJF";
  case SCHED_SRTF:     return "SRTF";
  case SCHED_RR:       return "Round-Robin";
  case SCHED_PRIORITY: return "Priority+Aging";
  case SCHED_MLFQ:     return "MLFQ";
  default:             return "Unknown";
  }
}
