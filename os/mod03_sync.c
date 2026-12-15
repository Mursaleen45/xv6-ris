#include "os/mod03_sync.h"

static os_s32
wq_push(OsWaitQueue *q, os_s32 pid)
{
  if (!q || q->count >= OS_MAX_WAITERS) {
    return OS_ERR_FULL;
  }
  q->pids[q->tail] = pid;
  q->tail          = (q->tail + 1u) % OS_MAX_WAITERS;
  q->count++;
  return OS_OK;
}

static os_s32
wq_pop(OsWaitQueue *q)
{
  if (!q || q->count == 0) {
    return 0;
  }
  os_s32 pid = q->pids[q->head];
  q->head    = (q->head + 1u) % OS_MAX_WAITERS;
  q->count--;
  return pid;
}

static os_u32
sync_channel_id(const void *obj)
{
  os_u64 addr = (os_u64)(unsigned long)obj;
  os_u32 ch   = (os_u32)((addr ^ (addr >> 16)) & 0x7FFFFFFFu);
  return (ch == 0) ? 1u : ch;
}

static void
maybe_block_proc(OsProcTable *pt, os_s32 pid, const void *obj)
{
  if (pt && pid > 0) {
    proc_block(pt, pid, sync_channel_id(obj));
  }
}

static void
maybe_wake_single_proc(OsProcTable *pt, os_s32 pid)
{
  if (pt && pid > 0) {
    OsPCB *p = proc_find(pt, pid);
    if (p && p->state == PROC_BLOCKED) {
      p->state        = PROC_READY;
      p->wait_channel = 0;
      pt->total_wakeups++;
    }
  }
}

/* ================= Mutex ================= */

void
mutex_init(OsMutex *m, const char *name)
{
  if (!m) {
    return;
  }
  os_zero(m, sizeof(*m));
  os_strcpy(m->name, name ? name : "mutex", OS_NAME_LEN);
}

os_s32
mutex_trylock(OsMutex *m, os_s32 pid)
{
  if (!m || pid <= 0) {
    return OS_ERR_INVALID;
  }
  if (!m->locked) {
    m->locked    = 1;
    m->owner_pid = pid;
    m->acquires++;
    return OS_OK;
  }
  m->contentions++;
  return OS_ERR_WOULDBLOCK;
}

os_s32
mutex_lock(OsMutex *m, os_s32 pid, OsProcTable *pt)
{
  if (!m || pid <= 0) {
    return OS_ERR_INVALID;
  }
  if (!m->locked) {
    m->locked    = 1;
    m->owner_pid = pid;
    m->acquires++;
    return OS_OK;
  }
  if (m->owner_pid == pid) {
    return OS_ERR_DEADLOCK; /* Self-deadlock on non-recursive mutex */
  }
  m->contentions++;
  if (wq_push(&m->waiters, pid) < 0) {
    return OS_ERR_FULL;
  }
  maybe_block_proc(pt, pid, m);
  return OS_ERR_WOULDBLOCK;
}

os_s32
mutex_unlock(OsMutex *m, os_s32 pid, OsProcTable *pt, os_s32 *woken_pid)
{
  if (woken_pid) {
    *woken_pid = 0;
  }
  if (!m || pid <= 0) {
    return OS_ERR_INVALID;
  }
  if (!m->locked || m->owner_pid != pid) {
    return OS_ERR_PERM;
  }
  m->releases++;

  if (m->waiters.count > 0) {
    /* Hand ownership directly to next FIFO waiter */
    os_s32 next  = wq_pop(&m->waiters);
    m->owner_pid = next;
    m->acquires++;
    maybe_wake_single_proc(pt, next);
    if (woken_pid) {
      *woken_pid = next;
    }
  } else {
    m->locked    = 0;
    m->owner_pid = 0;
  }
  return OS_OK;
}

/* ================= Semaphore ================= */

void
sem_init(OsSemaphore *s, const char *name, os_s32 initial, os_s32 max_val)
{
  if (!s) {
    return;
  }
  os_zero(s, sizeof(*s));
  os_strcpy(s->name, name ? name : "sem", OS_NAME_LEN);
  s->value     = initial;
  s->max_value = (max_val > 0) ? max_val : 0x7FFFFFFF;
}

os_s32
sem_trywait(OsSemaphore *s)
{
  if (!s) {
    return OS_ERR_INVALID;
  }
  if (s->value > 0) {
    s->value--;
    s->waits++;
    return OS_OK;
  }
  return OS_ERR_WOULDBLOCK;
}

os_s32
sem_wait(OsSemaphore *s, os_s32 pid, OsProcTable *pt)
{
  if (!s || pid <= 0) {
    return OS_ERR_INVALID;
  }
  s->waits++;
  if (s->value > 0) {
    s->value--;
    return OS_OK;
  }
  if (wq_push(&s->waiters, pid) < 0) {
    return OS_ERR_FULL;
  }
  s->value--;
  s->blocks++;
  maybe_block_proc(pt, pid, s);
  return OS_ERR_WOULDBLOCK;
}

os_s32
sem_signal(OsSemaphore *s, OsProcTable *pt, os_s32 *woken_pid)
{
  if (woken_pid) {
    *woken_pid = 0;
  }
  if (!s) {
    return OS_ERR_INVALID;
  }
  if (s->value >= s->max_value) {
    return OS_ERR_FULL;
  }
  s->signals++;
  s->value++;
  if (s->waiters.count > 0) {
    os_s32 next = wq_pop(&s->waiters);
    maybe_wake_single_proc(pt, next);
    if (woken_pid) {
      *woken_pid = next;
    }
  }
  return OS_OK;
}

/* ================= Condition Variable ================= */

void
cond_init(OsCondVar *cv, const char *name)
{
  if (!cv) {
    return;
  }
  os_zero(cv, sizeof(*cv));
  os_strcpy(cv->name, name ? name : "cond", OS_NAME_LEN);
}

os_s32
cond_wait(OsCondVar *cv, OsMutex *m, os_s32 pid, OsProcTable *pt)
{
  if (!cv || !m || pid <= 0) {
    return OS_ERR_INVALID;
  }
  if (!m->locked || m->owner_pid != pid) {
    return OS_ERR_PERM;
  }
  if (wq_push(&cv->waiters, pid) < 0) {
    return OS_ERR_FULL;
  }
  cv->wait_count++;
  mutex_unlock(m, pid, pt, 0);
  maybe_block_proc(pt, pid, cv);
  return OS_ERR_WOULDBLOCK;
}

os_s32
cond_signal(OsCondVar *cv, OsProcTable *pt, os_s32 *woken_pid)
{
  if (woken_pid) {
    *woken_pid = 0;
  }
  if (!cv) {
    return OS_ERR_INVALID;
  }
  cv->signal_count++;
  if (cv->waiters.count > 0) {
    os_s32 next = wq_pop(&cv->waiters);
    maybe_wake_single_proc(pt, next);
    if (woken_pid) {
      *woken_pid = next;
    }
  }
  return OS_OK;
}

os_u32
cond_broadcast(OsCondVar *cv, OsProcTable *pt)
{
  if (!cv) {
    return 0;
  }
  cv->broadcast_count++;
  os_u32 woken = 0;
  while (cv->waiters.count > 0) {
    os_s32 next = wq_pop(&cv->waiters);
    maybe_wake_single_proc(pt, next);
    woken++;
  }
  return woken;
}

/* ================= Reader-Writer Lock ================= */

void
rwlock_init(OsRWLock *rw, const char *name, os_u8 writer_prefer)
{
  if (!rw) {
    return;
  }
  os_zero(rw, sizeof(*rw));
  os_strcpy(rw->name, name ? name : "rwlock", OS_NAME_LEN);
  rw->writer_prefer = writer_prefer ? 1u : 0u;
}

os_s32
rwlock_rdlock(OsRWLock *rw, os_s32 pid, OsProcTable *pt)
{
  if (!rw || pid <= 0) {
    return OS_ERR_INVALID;
  }
  if (rw->writer_active ||
      (rw->writer_prefer && rw->writer_waiters.count > 0)) {
    rw->conflicts++;
    if (wq_push(&rw->reader_waiters, pid) < 0) {
      return OS_ERR_FULL;
    }
    maybe_block_proc(pt, pid, rw);
    return OS_ERR_WOULDBLOCK;
  }
  rw->active_readers++;
  rw->read_locks++;
  return OS_OK;
}

os_s32
rwlock_rdunlock(OsRWLock *rw, OsProcTable *pt, os_s32 *woken_writer)
{
  if (woken_writer) {
    *woken_writer = 0;
  }
  if (!rw || rw->active_readers == 0) {
    return OS_ERR_INVALID;
  }
  rw->active_readers--;
  if (rw->active_readers == 0 && rw->writer_waiters.count > 0) {
    os_s32 wp         = wq_pop(&rw->writer_waiters);
    rw->writer_active = 1;
    rw->writer_pid    = wp;
    rw->write_locks++;
    maybe_wake_single_proc(pt, wp);
    if (woken_writer) {
      *woken_writer = wp;
    }
  }
  return OS_OK;
}

os_s32
rwlock_wrlock(OsRWLock *rw, os_s32 pid, OsProcTable *pt)
{
  if (!rw || pid <= 0) {
    return OS_ERR_INVALID;
  }
  if (rw->writer_active || rw->active_readers > 0) {
    rw->conflicts++;
    if (wq_push(&rw->writer_waiters, pid) < 0) {
      return OS_ERR_FULL;
    }
    maybe_block_proc(pt, pid, rw);
    return OS_ERR_WOULDBLOCK;
  }
  rw->writer_active = 1;
  rw->writer_pid    = pid;
  rw->write_locks++;
  return OS_OK;
}

os_s32
rwlock_wrunlock(OsRWLock *rw, os_s32 pid, OsProcTable *pt, os_u32 *woken_count)
{
  if (woken_count) {
    *woken_count = 0;
  }
  if (!rw || !rw->writer_active || rw->writer_pid != pid) {
    return OS_ERR_PERM;
  }
  rw->writer_active = 0;
  rw->writer_pid    = 0;

  if (rw->writer_prefer && rw->writer_waiters.count > 0) {
    os_s32 wp         = wq_pop(&rw->writer_waiters);
    rw->writer_active = 1;
    rw->writer_pid    = wp;
    rw->write_locks++;
    maybe_wake_single_proc(pt, wp);
    if (woken_count) {
      *woken_count = 1;
    }
  } else if (rw->reader_waiters.count > 0) {
    os_u32 woken = 0;
    while (rw->reader_waiters.count > 0) {
      os_s32 rp = wq_pop(&rw->reader_waiters);
      rw->active_readers++;
      rw->read_locks++;
      maybe_wake_single_proc(pt, rp);
      woken++;
    }
    if (woken_count) {
      *woken_count = woken;
    }
  } else if (rw->writer_waiters.count > 0) {
    os_s32 wp         = wq_pop(&rw->writer_waiters);
    rw->writer_active = 1;
    rw->writer_pid    = wp;
    rw->write_locks++;
    maybe_wake_single_proc(pt, wp);
    if (woken_count) {
      *woken_count = 1;
    }
  }
  return OS_OK;
}

/* ================= Bounded Producer-Consumer Buffer ================= */

os_s32
bbuf_init(OsBoundedBuf *bb, os_u32 capacity)
{
  if (!bb || capacity == 0 || capacity > OS_BOUNDED_BUF_CAP) {
    return OS_ERR_INVALID;
  }
  os_zero(bb, sizeof(*bb));
  bb->capacity = capacity;
  mutex_init(&bb->lock, "bbuf_mtx");
  sem_init(&bb->empty_slots, "bbuf_empty", (os_s32)capacity, (os_s32)capacity);
  sem_init(&bb->full_slots, "bbuf_full", 0, (os_s32)capacity);
  return OS_OK;
}

os_s32
bbuf_produce(OsBoundedBuf *bb, os_s32 pid, os_u32 item, OsProcTable *pt)
{
  if (!bb || pid <= 0) {
    return OS_ERR_INVALID;
  }
  os_s32 rc = sem_wait(&bb->empty_slots, pid, pt);
  if (rc != OS_OK) {
    return rc;
  }
  rc = mutex_lock(&bb->lock, pid, pt);
  if (rc != OS_OK) {
    sem_signal(&bb->empty_slots, pt, 0);
    return rc;
  }

  bb->items[bb->tail] = item;
  bb->tail            = (bb->tail + 1u) % bb->capacity;
  bb->count++;
  bb->produced++;

  mutex_unlock(&bb->lock, pid, pt, 0);
  sem_signal(&bb->full_slots, pt, 0);
  return OS_OK;
}

os_s32
bbuf_consume(OsBoundedBuf *bb, os_s32 pid, os_u32 *item_out, OsProcTable *pt)
{
  if (!bb || pid <= 0 || !item_out) {
    return OS_ERR_INVALID;
  }
  os_s32 rc = sem_wait(&bb->full_slots, pid, pt);
  if (rc != OS_OK) {
    return rc;
  }
  rc = mutex_lock(&bb->lock, pid, pt);
  if (rc != OS_OK) {
    sem_signal(&bb->full_slots, pt, 0);
    return rc;
  }

  *item_out = bb->items[bb->head];
  bb->head  = (bb->head + 1u) % bb->capacity;
  bb->count--;
  bb->consumed++;

  mutex_unlock(&bb->lock, pid, pt, 0);
  sem_signal(&bb->empty_slots, pt, 0);
  return OS_OK;
}
