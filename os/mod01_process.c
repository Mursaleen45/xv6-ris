#include "os/mod01_process.h"

void
proc_table_init(OsProcTable *pt)
{
  if (!pt) {
    return;
  }
  os_zero(pt, sizeof(*pt));
  pt->next_pid = 1;
}

static OsPCB *
alloc_pcb_slot(OsProcTable *pt)
{
  for (os_u32 i = 0; i < OS_MAX_PROCS; i++) {
    if (pt->procs[i].state == PROC_UNUSED) {
      return &pt->procs[i];
    }
  }
  return 0;
}

os_s32
proc_create(OsProcTable *pt, const char *name, os_s32 ppid,
            os_u32 arrival, os_u32 burst, os_u32 priority)
{
  if (!pt || burst == 0) {
    return OS_ERR_INVALID;
  }
  OsPCB *p = alloc_pcb_slot(pt);
  if (!p) {
    return OS_ERR_FULL;
  }

  os_zero(p, sizeof(*p));
  p->pid            = pt->next_pid++;
  p->ppid           = ppid;
  p->uid            = 0;
  os_strcpy(p->name, name ? name : "proc", OS_NAME_LEN);
  p->state          = PROC_NEW;
  p->priority       = (priority > 7u) ? 7u : priority;
  p->base_priority  = p->priority;
  p->arrival_time   = arrival;
  p->burst_time     = burst;
  p->remaining_time = burst;

  pt->total_created++;
  return p->pid;
}

os_s32
proc_fork(OsProcTable *pt, os_s32 parent_pid, const char *child_name)
{
  if (!pt) {
    return OS_ERR_INVALID;
  }
  OsPCB *parent = proc_find(pt, parent_pid);
  if (!parent || parent->state == PROC_UNUSED ||
      parent->state == PROC_ZOMBIE || parent->state == PROC_TERMINATED) {
    return OS_ERR_NOTFOUND;
  }

  OsPCB *child = alloc_pcb_slot(pt);
  if (!child) {
    return OS_ERR_FULL;
  }

  os_copy(child, parent, sizeof(*child));
  child->pid              = pt->next_pid++;
  child->ppid             = parent->pid;
  child->state            = PROC_READY;
  child->started          = 0;
  child->start_time       = 0;
  child->finish_time      = 0;
  child->waiting_time     = 0;
  child->turnaround_time  = 0;
  child->response_time    = 0;
  child->context_switches = 0;
  child->wait_channel     = 0;
  child->exit_code        = 0;
  child->slice_used       = 0;
  child->age_ticks        = 0;
  if (child_name) {
    os_strcpy(child->name, child_name, OS_NAME_LEN);
  }

  pt->total_created++;
  pt->total_forked++;
  return child->pid;
}

OsPCB *
proc_find(OsProcTable *pt, os_s32 pid)
{
  if (!pt || pid <= 0) {
    return 0;
  }
  for (os_u32 i = 0; i < OS_MAX_PROCS; i++) {
    if (pt->procs[i].state != PROC_UNUSED && pt->procs[i].pid == pid) {
      return &pt->procs[i];
    }
  }
  return 0;
}

const OsPCB *
proc_find_const(const OsProcTable *pt, os_s32 pid)
{
  if (!pt || pid <= 0) {
    return 0;
  }
  for (os_u32 i = 0; i < OS_MAX_PROCS; i++) {
    if (pt->procs[i].state != PROC_UNUSED && pt->procs[i].pid == pid) {
      return &pt->procs[i];
    }
  }
  return 0;
}

os_s32
proc_admit(OsProcTable *pt, os_s32 pid)
{
  OsPCB *p = proc_find(pt, pid);
  if (!p) {
    return OS_ERR_NOTFOUND;
  }
  if (p->state != PROC_NEW) {
    return OS_ERR_INVALID;
  }
  p->state = PROC_READY;
  return OS_OK;
}

os_s32
proc_dispatch(OsProcTable *pt, os_s32 pid, os_u32 now)
{
  OsPCB *p = proc_find(pt, pid);
  if (!p) {
    return OS_ERR_NOTFOUND;
  }
  if (p->state != PROC_READY) {
    return OS_ERR_INVALID;
  }
  p->state = PROC_RUNNING;
  if (!p->started) {
    p->started       = 1;
    p->start_time    = now;
    p->response_time = (now >= p->arrival_time) ? (now - p->arrival_time) : 0;
  }
  p->context_switches++;
  p->slice_used = 0;
  p->age_ticks  = 0;
  pt->total_context_switches++;
  return OS_OK;
}

os_s32
proc_preempt(OsProcTable *pt, os_s32 pid)
{
  OsPCB *p = proc_find(pt, pid);
  if (!p) {
    return OS_ERR_NOTFOUND;
  }
  if (p->state != PROC_RUNNING) {
    return OS_ERR_INVALID;
  }
  p->state = PROC_READY;
  return OS_OK;
}

os_s32
proc_block(OsProcTable *pt, os_s32 pid, os_u32 channel)
{
  OsPCB *p = proc_find(pt, pid);
  if (!p) {
    return OS_ERR_NOTFOUND;
  }
  if (p->state != PROC_RUNNING && p->state != PROC_READY) {
    return OS_ERR_INVALID;
  }
  p->state        = PROC_BLOCKED;
  p->wait_channel = channel;
  pt->total_blocks++;
  return OS_OK;
}

os_u32
proc_wakeup(OsProcTable *pt, os_u32 channel)
{
  if (!pt) {
    return 0;
  }
  os_u32 woken = 0;
  for (os_u32 i = 0; i < OS_MAX_PROCS; i++) {
    if (pt->procs[i].state == PROC_BLOCKED &&
        pt->procs[i].wait_channel == channel) {
      pt->procs[i].state        = PROC_READY;
      pt->procs[i].wait_channel = 0;
      woken++;
    }
  }
  pt->total_wakeups += woken;
  return woken;
}

os_s32
proc_exit(OsProcTable *pt, os_s32 pid, os_s32 exit_code, os_u32 now)
{
  OsPCB *p = proc_find(pt, pid);
  if (!p) {
    return OS_ERR_NOTFOUND;
  }
  if (p->state == PROC_ZOMBIE || p->state == PROC_TERMINATED) {
    return OS_ERR_INVALID;
  }

  /* Reparent any live/zombie children to init (PID 1) */
  for (os_u32 i = 0; i < OS_MAX_PROCS; i++) {
    OsPCB *c = &pt->procs[i];
    if (c->state != PROC_UNUSED && c->ppid == p->pid && c->pid != p->pid) {
      c->ppid = 1;
      pt->orphans_reparented++;
    }
  }

  p->exit_code       = exit_code;
  p->finish_time     = now;
  p->turnaround_time = (now >= p->arrival_time) ? (now - p->arrival_time) : 0;
  p->remaining_time  = 0;
  p->state           = PROC_ZOMBIE;
  pt->total_exited++;
  return OS_OK;
}

os_s32
proc_wait(OsProcTable *pt, os_s32 parent_pid,
          os_s32 *child_pid_out, os_s32 *exit_code_out)
{
  if (!pt || parent_pid <= 0) {
    return OS_ERR_INVALID;
  }
  os_u8 has_children = 0;
  for (os_u32 i = 0; i < OS_MAX_PROCS; i++) {
    OsPCB *c = &pt->procs[i];
    if (c->state == PROC_UNUSED || c->ppid != parent_pid) {
      continue;
    }
    has_children = 1;
    if (c->state == PROC_ZOMBIE) {
      if (child_pid_out) {
        *child_pid_out = c->pid;
      }
      if (exit_code_out) {
        *exit_code_out = c->exit_code;
      }
      c->state = PROC_TERMINATED;
      pt->total_reaped++;
      return OS_OK;
    }
  }
  return has_children ? OS_ERR_WOULDBLOCK : OS_ERR_NOTFOUND;
}

os_u32
proc_count_by_state(const OsProcTable *pt, OsProcState state)
{
  if (!pt) {
    return 0;
  }
  os_u32 cnt = 0;
  for (os_u32 i = 0; i < OS_MAX_PROCS; i++) {
    if (pt->procs[i].state == state) {
      cnt++;
    }
  }
  return cnt;
}

os_u32
proc_count_active(const OsProcTable *pt)
{
  if (!pt) {
    return 0;
  }
  os_u32 cnt = 0;
  for (os_u32 i = 0; i < OS_MAX_PROCS; i++) {
    OsProcState st = pt->procs[i].state;
    if (st != PROC_UNUSED && st != PROC_TERMINATED) {
      cnt++;
    }
  }
  return cnt;
}

const char *
proc_state_name(OsProcState state)
{
  switch (state) {
  case PROC_UNUSED:     return "UNUSED";
  case PROC_NEW:        return "NEW";
  case PROC_READY:      return "READY";
  case PROC_RUNNING:    return "RUNNING";
  case PROC_BLOCKED:    return "BLOCKED";
  case PROC_ZOMBIE:     return "ZOMBIE";
  case PROC_TERMINATED: return "TERM";
  default:              return "UNKNOWN";
  }
}
