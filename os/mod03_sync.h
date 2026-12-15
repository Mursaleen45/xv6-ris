#ifndef OS_MOD03_SYNC_H
#define OS_MOD03_SYNC_H

#include "os/os_types.h"
#include "os/mod01_process.h"

/*
 * Module 03: Synchronization Primitives
 * Implements:
 *   - Mutual Exclusion Lock (OsMutex) with ownership & FIFO wait queue
 *   - Counting & Binary Semaphore (OsSemaphore) with P(wait)/V(signal)
 *   - Condition Variable (OsCondVar) with wait/signal/broadcast
 *   - Reader-Writer Lock (OsRWLock) with writer-preference starvation avoidance
 *   - Bounded Producer-Consumer Buffer (OsBoundedBuf) built on Mutex + Semaphores
 */

typedef struct {
  os_s32 pids[OS_MAX_WAITERS];
  os_u32 head;
  os_u32 tail;
  os_u32 count;
} OsWaitQueue;

typedef struct {
  char        name[OS_NAME_LEN];
  os_u8       locked;
  os_s32      owner_pid;
  OsWaitQueue waiters;
  os_u32      acquires;
  os_u32      releases;
  os_u32      contentions;
} OsMutex;

typedef struct {
  char        name[OS_NAME_LEN];
  os_s32      value;
  os_s32      max_value;
  OsWaitQueue waiters;
  os_u32      waits;
  os_u32      signals;
  os_u32      blocks;
} OsSemaphore;

typedef struct {
  char        name[OS_NAME_LEN];
  OsWaitQueue waiters;
  os_u32      wait_count;
  os_u32      signal_count;
  os_u32      broadcast_count;
} OsCondVar;

typedef struct {
  char        name[OS_NAME_LEN];
  os_u32      active_readers;
  os_u8       writer_active;
  os_s32      writer_pid;
  os_u8       writer_prefer;
  OsWaitQueue reader_waiters;
  OsWaitQueue writer_waiters;
  os_u32      read_locks;
  os_u32      write_locks;
  os_u32      conflicts;
} OsRWLock;

#define OS_BOUNDED_BUF_CAP 16

typedef struct {
  os_u32      items[OS_BOUNDED_BUF_CAP];
  os_u32      capacity;
  os_u32      head;
  os_u32      tail;
  os_u32      count;
  OsMutex     lock;
  OsSemaphore empty_slots;
  OsSemaphore full_slots;
  os_u32      produced;
  os_u32      consumed;
} OsBoundedBuf;

/* Mutex API */
void   mutex_init(OsMutex *m, const char *name);
os_s32 mutex_lock(OsMutex *m, os_s32 pid, OsProcTable *pt);
os_s32 mutex_trylock(OsMutex *m, os_s32 pid);
os_s32 mutex_unlock(OsMutex *m, os_s32 pid, OsProcTable *pt, os_s32 *woken_pid);

/* Semaphore API */
void   sem_init(OsSemaphore *s, const char *name, os_s32 initial, os_s32 max_val);
os_s32 sem_wait(OsSemaphore *s, os_s32 pid, OsProcTable *pt);
os_s32 sem_trywait(OsSemaphore *s);
os_s32 sem_signal(OsSemaphore *s, OsProcTable *pt, os_s32 *woken_pid);

/* Condition Variable API */
void   cond_init(OsCondVar *cv, const char *name);
os_s32 cond_wait(OsCondVar *cv, OsMutex *m, os_s32 pid, OsProcTable *pt);
os_s32 cond_signal(OsCondVar *cv, OsProcTable *pt, os_s32 *woken_pid);
os_u32 cond_broadcast(OsCondVar *cv, OsProcTable *pt);

/* Reader-Writer Lock API */
void   rwlock_init(OsRWLock *rw, const char *name, os_u8 writer_prefer);
os_s32 rwlock_rdlock(OsRWLock *rw, os_s32 pid, OsProcTable *pt);
os_s32 rwlock_rdunlock(OsRWLock *rw, OsProcTable *pt, os_s32 *woken_writer);
os_s32 rwlock_wrlock(OsRWLock *rw, os_s32 pid, OsProcTable *pt);
os_s32 rwlock_wrunlock(OsRWLock *rw, os_s32 pid, OsProcTable *pt, os_u32 *woken_count);

/* Bounded Producer-Consumer Buffer API */
os_s32 bbuf_init(OsBoundedBuf *bb, os_u32 capacity);
os_s32 bbuf_produce(OsBoundedBuf *bb, os_s32 pid, os_u32 item, OsProcTable *pt);
os_s32 bbuf_consume(OsBoundedBuf *bb, os_s32 pid, os_u32 *item_out, OsProcTable *pt);

#endif /* OS_MOD03_SYNC_H */
