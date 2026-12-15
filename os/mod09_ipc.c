#include "os/mod09_ipc.h"

void
ipc_init(OsIpcManager *ipc)
{
  if (!ipc) {
    return;
  }
  os_zero(ipc, sizeof(*ipc));
}

/* ================= Pipes ================= */

os_s32
ipc_pipe_create(OsIpcManager *ipc)
{
  if (!ipc) {
    return OS_ERR_INVALID;
  }
  for (os_u32 i = 0; i < OS_IPC_MAX_PIPES; i++) {
    if (!ipc->pipes[i].in_use) {
      os_zero(&ipc->pipes[i], sizeof(ipc->pipes[i]));
      ipc->pipes[i].in_use     = 1;
      ipc->pipes[i].read_open  = 1;
      ipc->pipes[i].write_open = 1;
      ipc->pipes_created++;
      return (os_s32)i;
    }
  }
  return OS_ERR_FULL;
}

os_s32
ipc_pipe_write(OsIpcManager *ipc, os_s32 pipe_id, const void *src, os_u32 len)
{
  if (!ipc || !src || pipe_id < 0 || (os_u32)pipe_id >= OS_IPC_MAX_PIPES) {
    return OS_ERR_INVALID;
  }
  OsPipe *p = &ipc->pipes[pipe_id];
  if (!p->in_use || !p->write_open) {
    return OS_ERR_INVALID;
  }
  if (!p->read_open) {
    return OS_ERR_PERM; /* Broken pipe (EPIPE) */
  }
  if (len == 0) {
    return 0;
  }
  if (p->count >= OS_IPC_PIPE_BUF) {
    return OS_ERR_WOULDBLOCK;
  }

  const os_u8 *in = (const os_u8 *)src;
  os_u32 written  = 0;
  while (written < len && p->count < OS_IPC_PIPE_BUF) {
    p->buf[p->tail] = in[written++];
    p->tail         = (p->tail + 1u) % OS_IPC_PIPE_BUF;
    p->count++;
  }
  p->bytes_written      += written;
  ipc->total_pipe_bytes += written;
  return (os_s32)written;
}

os_s32
ipc_pipe_read(OsIpcManager *ipc, os_s32 pipe_id, void *dst, os_u32 len)
{
  if (!ipc || !dst || pipe_id < 0 || (os_u32)pipe_id >= OS_IPC_MAX_PIPES) {
    return OS_ERR_INVALID;
  }
  OsPipe *p = &ipc->pipes[pipe_id];
  if (!p->in_use || !p->read_open) {
    return OS_ERR_INVALID;
  }
  if (p->count == 0) {
    return p->write_open ? OS_ERR_WOULDBLOCK : 0; /* 0 == EOF */
  }

  os_u8 *out   = (os_u8 *)dst;
  os_u32 got   = 0;
  while (got < len && p->count > 0) {
    out[got++] = p->buf[p->head];
    p->head    = (p->head + 1u) % OS_IPC_PIPE_BUF;
    p->count--;
  }
  p->bytes_read += got;
  return (os_s32)got;
}

os_s32
ipc_pipe_close_read(OsIpcManager *ipc, os_s32 pipe_id)
{
  if (!ipc || pipe_id < 0 || (os_u32)pipe_id >= OS_IPC_MAX_PIPES ||
      !ipc->pipes[pipe_id].in_use) {
    return OS_ERR_INVALID;
  }
  ipc->pipes[pipe_id].read_open = 0;
  if (!ipc->pipes[pipe_id].write_open) {
    ipc->pipes[pipe_id].in_use = 0;
  }
  return OS_OK;
}

os_s32
ipc_pipe_close_write(OsIpcManager *ipc, os_s32 pipe_id)
{
  if (!ipc || pipe_id < 0 || (os_u32)pipe_id >= OS_IPC_MAX_PIPES ||
      !ipc->pipes[pipe_id].in_use) {
    return OS_ERR_INVALID;
  }
  ipc->pipes[pipe_id].write_open = 0;
  if (!ipc->pipes[pipe_id].read_open) {
    ipc->pipes[pipe_id].in_use = 0;
  }
  return OS_OK;
}

/* ================= Message Queues ================= */

os_s32
ipc_mq_create(OsIpcManager *ipc, os_u32 key, const char *name)
{
  if (!ipc) {
    return OS_ERR_INVALID;
  }
  for (os_u32 i = 0; i < OS_IPC_MAX_MQUEUES; i++) {
    if (ipc->mqueues[i].in_use && ipc->mqueues[i].key == key) {
      return OS_ERR_EXISTS;
    }
  }
  for (os_u32 i = 0; i < OS_IPC_MAX_MQUEUES; i++) {
    if (!ipc->mqueues[i].in_use) {
      os_zero(&ipc->mqueues[i], sizeof(ipc->mqueues[i]));
      ipc->mqueues[i].in_use = 1;
      ipc->mqueues[i].key    = key;
      os_strcpy(ipc->mqueues[i].name, name ? name : "mq", OS_NAME_LEN);
      ipc->mqueues_created++;
      return (os_s32)i;
    }
  }
  return OS_ERR_FULL;
}

os_s32
ipc_mq_send(OsIpcManager *ipc, os_s32 mq_id, os_s32 sender_pid,
            os_u32 msg_type, os_u32 priority,
            const void *data, os_u32 len)
{
  if (!ipc || mq_id < 0 || (os_u32)mq_id >= OS_IPC_MAX_MQUEUES ||
      len > OS_IPC_MSG_MAX || (len > 0 && !data)) {
    return OS_ERR_INVALID;
  }
  OsMsgQueue *mq = &ipc->mqueues[mq_id];
  if (!mq->in_use) {
    return OS_ERR_NOTFOUND;
  }
  if (mq->count >= OS_IPC_MQ_DEPTH) {
    return OS_ERR_WOULDBLOCK;
  }

  OsIpcMsg *m = &mq->msgs[mq->count++];
  os_zero(m, sizeof(*m));
  m->sender_pid = sender_pid;
  m->msg_type   = msg_type;
  m->priority   = priority;
  m->len        = len;
  if (len > 0) {
    os_copy(m->data, data, len);
  }
  mq->sent_total++;
  ipc->total_messages++;
  return OS_OK;
}

os_s32
ipc_mq_recv(OsIpcManager *ipc, os_s32 mq_id, os_u32 want_type,
            OsIpcMsg *msg_out)
{
  if (!ipc || !msg_out || mq_id < 0 || (os_u32)mq_id >= OS_IPC_MAX_MQUEUES) {
    return OS_ERR_INVALID;
  }
  OsMsgQueue *mq = &ipc->mqueues[mq_id];
  if (!mq->in_use) {
    return OS_ERR_NOTFOUND;
  }
  if (mq->count == 0) {
    return OS_ERR_WOULDBLOCK;
  }

  os_s32 chosen = -1;
  if (want_type > 0) {
    for (os_u32 i = 0; i < mq->count; i++) {
      if (mq->msgs[i].msg_type == want_type) {
        chosen = (os_s32)i;
        break;
      }
    }
  } else {
    /* Pick highest priority (numerically smallest), FIFO tie-break */
    chosen = 0;
    for (os_u32 i = 1; i < mq->count; i++) {
      if (mq->msgs[i].priority < mq->msgs[chosen].priority) {
        chosen = (os_s32)i;
      }
    }
  }

  if (chosen < 0) {
    return OS_ERR_WOULDBLOCK;
  }

  *msg_out = mq->msgs[chosen];
  for (os_u32 i = (os_u32)chosen; i + 1u < mq->count; i++) {
    mq->msgs[i] = mq->msgs[i + 1u];
  }
  mq->count--;
  mq->recv_total++;
  return OS_OK;
}

os_s32
ipc_mq_destroy(OsIpcManager *ipc, os_s32 mq_id)
{
  if (!ipc || mq_id < 0 || (os_u32)mq_id >= OS_IPC_MAX_MQUEUES ||
      !ipc->mqueues[mq_id].in_use) {
    return OS_ERR_INVALID;
  }
  ipc->mqueues[mq_id].in_use = 0;
  return OS_OK;
}

/* ================= Shared Memory ================= */

static OsShmAttach *
find_shm_attach(OsShmSeg *seg, os_s32 pid)
{
  for (os_u32 i = 0; i < OS_SHM_MAX_ATTACH; i++) {
    if (seg->attaches[i].active && seg->attaches[i].pid == pid) {
      return &seg->attaches[i];
    }
  }
  return 0;
}

os_s32
ipc_shm_create(OsIpcManager *ipc, os_u32 key, const char *name, os_u32 size)
{
  if (!ipc || size == 0 || size > OS_IPC_SHM_SIZE) {
    return OS_ERR_INVALID;
  }
  for (os_u32 i = 0; i < OS_IPC_MAX_SHM; i++) {
    if (ipc->shms[i].in_use && ipc->shms[i].key == key) {
      return OS_ERR_EXISTS;
    }
  }
  for (os_u32 i = 0; i < OS_IPC_MAX_SHM; i++) {
    if (!ipc->shms[i].in_use) {
      os_zero(&ipc->shms[i], sizeof(ipc->shms[i]));
      ipc->shms[i].in_use = 1;
      ipc->shms[i].key    = key;
      ipc->shms[i].size   = size;
      os_strcpy(ipc->shms[i].name, name ? name : "shm", OS_NAME_LEN);
      ipc->shms_created++;
      return (os_s32)i;
    }
  }
  return OS_ERR_FULL;
}

os_s32
ipc_shm_attach(OsIpcManager *ipc, os_s32 shm_id, os_s32 pid, os_u8 read_only)
{
  if (!ipc || pid <= 0 || shm_id < 0 || (os_u32)shm_id >= OS_IPC_MAX_SHM) {
    return OS_ERR_INVALID;
  }
  OsShmSeg *seg = &ipc->shms[shm_id];
  if (!seg->in_use) {
    return OS_ERR_NOTFOUND;
  }
  if (find_shm_attach(seg, pid)) {
    return OS_ERR_EXISTS;
  }
  for (os_u32 i = 0; i < OS_SHM_MAX_ATTACH; i++) {
    if (!seg->attaches[i].active) {
      seg->attaches[i].active    = 1;
      seg->attaches[i].pid       = pid;
      seg->attaches[i].read_only = read_only ? 1u : 0u;
      seg->refcount++;
      return OS_OK;
    }
  }
  return OS_ERR_FULL;
}

os_s32
ipc_shm_write(OsIpcManager *ipc, os_s32 shm_id, os_s32 pid,
              os_u32 offset, const void *src, os_u32 len)
{
  if (!ipc || !src || shm_id < 0 || (os_u32)shm_id >= OS_IPC_MAX_SHM) {
    return OS_ERR_INVALID;
  }
  OsShmSeg *seg = &ipc->shms[shm_id];
  if (!seg->in_use) {
    return OS_ERR_NOTFOUND;
  }
  OsShmAttach *att = find_shm_attach(seg, pid);
  if (!att) {
    return OS_ERR_PERM;
  }
  if (att->read_only) {
    return OS_ERR_PERM;
  }
  if (offset > seg->size || len > seg->size - offset) {
    return OS_ERR_INVALID;
  }
  os_copy(&seg->data[offset], src, len);
  seg->writes++;
  ipc->total_shm_ops++;
  return (os_s32)len;
}

os_s32
ipc_shm_read(OsIpcManager *ipc, os_s32 shm_id, os_s32 pid,
             os_u32 offset, void *dst, os_u32 len)
{
  if (!ipc || !dst || shm_id < 0 || (os_u32)shm_id >= OS_IPC_MAX_SHM) {
    return OS_ERR_INVALID;
  }
  OsShmSeg *seg = &ipc->shms[shm_id];
  if (!seg->in_use) {
    return OS_ERR_NOTFOUND;
  }
  if (!find_shm_attach(seg, pid)) {
    return OS_ERR_PERM;
  }
  if (offset > seg->size || len > seg->size - offset) {
    return OS_ERR_INVALID;
  }
  os_copy(dst, &seg->data[offset], len);
  seg->reads++;
  ipc->total_shm_ops++;
  return (os_s32)len;
}

os_s32
ipc_shm_detach(OsIpcManager *ipc, os_s32 shm_id, os_s32 pid)
{
  if (!ipc || shm_id < 0 || (os_u32)shm_id >= OS_IPC_MAX_SHM) {
    return OS_ERR_INVALID;
  }
  OsShmSeg *seg = &ipc->shms[shm_id];
  if (!seg->in_use) {
    return OS_ERR_NOTFOUND;
  }
  OsShmAttach *att = find_shm_attach(seg, pid);
  if (!att) {
    return OS_ERR_NOTFOUND;
  }
  att->active = 0;
  if (seg->refcount > 0) {
    seg->refcount--;
  }
  if (seg->unlinked && seg->refcount == 0) {
    seg->in_use = 0;
  }
  return OS_OK;
}

os_s32
ipc_shm_unlink(OsIpcManager *ipc, os_s32 shm_id)
{
  if (!ipc || shm_id < 0 || (os_u32)shm_id >= OS_IPC_MAX_SHM ||
      !ipc->shms[shm_id].in_use) {
    return OS_ERR_INVALID;
  }
  ipc->shms[shm_id].unlinked = 1;
  if (ipc->shms[shm_id].refcount == 0) {
    ipc->shms[shm_id].in_use = 0;
  }
  return OS_OK;
}
