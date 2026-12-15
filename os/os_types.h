#ifndef OS_TYPES_H
#define OS_TYPES_H

/*
 * Freestanding-compatible fixed-width types and utility helpers so all 10
 * Operating System modules compile cleanly both inside xv6-riscv (no libc)
 * and under native host GCC testbenches.
 */
typedef unsigned char      os_u8;
typedef signed char        os_s8;
typedef unsigned short     os_u16;
typedef signed short       os_s16;
typedef unsigned int       os_u32;
typedef signed int         os_s32;
typedef unsigned long long os_u64;
typedef signed long long   os_s64;

/* Common OS status / error codes */
#define OS_OK             0
#define OS_ERR_INVALID   -1
#define OS_ERR_FULL      -2
#define OS_ERR_NOTFOUND  -3
#define OS_ERR_NOMEM     -4
#define OS_ERR_WOULDBLOCK -5
#define OS_ERR_PERM      -6
#define OS_ERR_DEADLOCK  -7
#define OS_ERR_EXISTS    -8

/* Compact sizing constants (safe for xv6 userland & 4KB user stacks) */
#define OS_MAX_PROCS          24
#define OS_NAME_LEN           16
#define OS_MAX_WAITERS        16
#define OS_SCHED_TRACE_MAX    128
#define OS_MLFQ_LEVELS        3

#define OS_MAX_RES_TYPES      8
#define OS_BANKER_MAX_PROCS   16
#define OS_WFG_MAX_NODES      16

#define OS_MAX_MEM_BLOCKS     64
#define OS_BUDDY_MAX_ORDER    8   /* 2^8 = 256 leaf blocks */
#define OS_BUDDY_LEAF_COUNT   (1u << OS_BUDDY_MAX_ORDER)

#define OS_VM_MAX_VPAGES      64
#define OS_VM_MAX_FRAMES      32
#define OS_VM_TLB_SIZE        8
#define OS_VM_PAGE_SHIFT      12  /* 4096-byte pages */
#define OS_VM_PAGE_SIZE       (1u << OS_VM_PAGE_SHIFT)

#define OS_FS_MAX_INODES      32
#define OS_FS_MAX_BLOCKS      64
#define OS_FS_BLOCK_SIZE      64
#define OS_FS_DIRECT_PTRS     6
#define OS_FS_INDIRECT_PTRS   (OS_FS_BLOCK_SIZE / 4)
#define OS_FS_MAX_FDS         16
#define OS_FS_MAX_DIR_ENTRIES 16

#define OS_DISK_MAX_REQS      64

#define OS_IPC_MAX_PIPES      8
#define OS_IPC_PIPE_BUF       128
#define OS_IPC_MAX_MQUEUES    8
#define OS_IPC_MQ_DEPTH       12
#define OS_IPC_MSG_MAX        40
#define OS_IPC_MAX_SHM        8
#define OS_IPC_SHM_SIZE       128

#define OS_MAX_TRAP_VECTORS   32
#define OS_MAX_ACL_OBJECTS    16
#define OS_MAX_ACL_ENTRIES    8
#define OS_MAX_AUDIT_LOG      32

/* Freestanding memory & string utilities */
static inline void
os_zero(void *ptr, os_u32 len)
{
  os_u8 *p = (os_u8 *)ptr;
  for (os_u32 i = 0; i < len; i++) {
    p[i] = 0;
  }
}

static inline void
os_copy(void *dst, const void *src, os_u32 len)
{
  os_u8 *d       = (os_u8 *)dst;
  const os_u8 *s = (const os_u8 *)src;
  for (os_u32 i = 0; i < len; i++) {
    d[i] = s[i];
  }
}

static inline os_u32
os_strlen(const char *s)
{
  os_u32 n = 0;
  if (!s) {
    return 0;
  }
  while (s[n] != '\0') {
    n++;
  }
  return n;
}

static inline void
os_strcpy(char *dst, const char *src, os_u32 max_len)
{
  if (!dst || max_len == 0) {
    return;
  }
  if (!src) {
    dst[0] = '\0';
    return;
  }
  os_u32 i = 0;
  while (i + 1 < max_len && src[i] != '\0') {
    dst[i] = src[i];
    i++;
  }
  dst[i] = '\0';
}

static inline os_s32
os_strcmp(const char *a, const char *b)
{
  if (!a && !b) {
    return 0;
  }
  if (!a) {
    return -1;
  }
  if (!b) {
    return 1;
  }
  while (*a && (*a == *b)) {
    a++;
    b++;
  }
  return (os_s32)(os_u8)(*a) - (os_s32)(os_u8)(*b);
}

static inline os_u32
os_abs_diff(os_u32 a, os_u32 b)
{
  return (a >= b) ? (a - b) : (b - a);
}

#endif /* OS_TYPES_H */
