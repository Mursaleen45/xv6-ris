#ifndef OS_MOD09_IPC_H
#define OS_MOD09_IPC_H

#include "os/os_types.h"

/*
 * Module 09: Inter-Process Communication (IPC)
 * Implements 3 core OS IPC mechanisms:
 *   1. Ring-Buffer Pipes (unidirectional byte streams, EOF & broken-pipe checks)
 *   2. Priority & Typed Message Queues (keyed queues, priority & type filtering)
 *   3. Named Shared Memory Segments (attach/detach, refcount, RO enforcement, unlink)
 */

typedef struct {
  os_u8  in_use;
  os_u8  read_open;
  os_u8  write_open;
  os_u8  buf[OS_IPC_PIPE_BUF];
  os_u32 head;
  os_u32 tail;
  os_u32 count;
  os_u32 bytes_written;
  os_u32 bytes_read;
} OsPipe;

typedef struct {
  os_s32 sender_pid;
  os_u32 msg_type;
  os_u32 priority; /* 0 = highest urgency */
  os_u32 len;
  os_u8  data[OS_IPC_MSG_MAX];
} OsIpcMsg;

typedef struct {
  os_u8    in_use;
  os_u32   key;
  char     name[OS_NAME_LEN];
  OsIpcMsg msgs[OS_IPC_MQ_DEPTH];
  os_u32   count;
  os_u32   sent_total;
  os_u32   recv_total;
} OsMsgQueue;

#define OS_SHM_MAX_ATTACH 8

typedef struct {
  os_u8  active;
  os_s32 pid;
  os_u8  read_only;
} OsShmAttach;

typedef struct {
  os_u8       in_use;
  os_u8       unlinked;
  os_u32      key;
  char        name[OS_NAME_LEN];
  os_u32      size;
  os_u8       data[OS_IPC_SHM_SIZE];
  OsShmAttach attaches[OS_SHM_MAX_ATTACH];
  os_u32      refcount;
  os_u32      writes;
  os_u32      reads;
} OsShmSeg;

typedef struct {
  OsPipe     pipes[OS_IPC_MAX_PIPES];
  OsMsgQueue mqueues[OS_IPC_MAX_MQUEUES];
  OsShmSeg   shms[OS_IPC_MAX_SHM];

  /* Aggregate telemetry */
  os_u32 pipes_created;
  os_u32 mqueues_created;
  os_u32 shms_created;
  os_u32 total_messages;
  os_u32 total_pipe_bytes;
  os_u32 total_shm_ops;
} OsIpcManager;

void   ipc_init(OsIpcManager *ipc);

/* Pipes */
os_s32 ipc_pipe_create(OsIpcManager *ipc);
os_s32 ipc_pipe_write(OsIpcManager *ipc, os_s32 pipe_id, const void *src, os_u32 len);
os_s32 ipc_pipe_read(OsIpcManager *ipc, os_s32 pipe_id, void *dst, os_u32 len);
os_s32 ipc_pipe_close_read(OsIpcManager *ipc, os_s32 pipe_id);
os_s32 ipc_pipe_close_write(OsIpcManager *ipc, os_s32 pipe_id);

/* Message Queues */
os_s32 ipc_mq_create(OsIpcManager *ipc, os_u32 key, const char *name);
os_s32 ipc_mq_send(OsIpcManager *ipc, os_s32 mq_id, os_s32 sender_pid,
                   os_u32 msg_type, os_u32 priority,
                   const void *data, os_u32 len);
os_s32 ipc_mq_recv(OsIpcManager *ipc, os_s32 mq_id, os_u32 want_type,
                   OsIpcMsg *msg_out);
os_s32 ipc_mq_destroy(OsIpcManager *ipc, os_s32 mq_id);

/* Shared Memory */
os_s32 ipc_shm_create(OsIpcManager *ipc, os_u32 key, const char *name, os_u32 size);
os_s32 ipc_shm_attach(OsIpcManager *ipc, os_s32 shm_id, os_s32 pid, os_u8 read_only);
os_s32 ipc_shm_write(OsIpcManager *ipc, os_s32 shm_id, os_s32 pid,
                     os_u32 offset, const void *src, os_u32 len);
os_s32 ipc_shm_read(OsIpcManager *ipc, os_s32 shm_id, os_s32 pid,
                    os_u32 offset, void *dst, os_u32 len);
os_s32 ipc_shm_detach(OsIpcManager *ipc, os_s32 shm_id, os_s32 pid);
os_s32 ipc_shm_unlink(OsIpcManager *ipc, os_s32 shm_id);

#endif /* OS_MOD09_IPC_H */
