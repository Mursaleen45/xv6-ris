#ifndef OS_MOD10_TRAP_PROTECT_H
#define OS_MOD10_TRAP_PROTECT_H

#include "os/os_types.h"

/*
 * Module 10: Trap/Syscall Dispatcher & Protection / ACL Subsystem
 * Implements:
 *   - Hardware Privilege Rings (Ring 0 Kernel vs Ring 3 User)
 *   - Interrupt / Exception / System Call Vector Table with IRQ masking
 *   - Object-based Access Control List (ACL) with explicit deny-beats-allow,
 *     owner permissions, and root/kernel override
 *   - Circular Security & Trap Audit Log
 */

typedef enum {
  OS_PRIV_KERNEL = 0,
  OS_PRIV_USER   = 3
} OsPrivLevel;

typedef enum {
  TRAP_KIND_NONE      = 0,
  TRAP_KIND_EXCEPTION = 1,
  TRAP_KIND_IRQ       = 2,
  TRAP_KIND_SYSCALL   = 3
} OsTrapKind;

/* Standard vector numbers */
#define TRAP_VEC_DIV_ZERO    0u
#define TRAP_VEC_ILLEGAL     1u
#define TRAP_VEC_PAGE_FAULT  2u
#define TRAP_VEC_PROT_FAULT  3u
#define TRAP_VEC_TIMER_IRQ   8u
#define TRAP_VEC_DISK_IRQ    9u
#define TRAP_VEC_UART_IRQ    10u
#define TRAP_VEC_SYSCALL_GETPID  16u
#define TRAP_VEC_SYSCALL_WRITE   17u
#define TRAP_VEC_SYSCALL_OPEN    18u
#define TRAP_VEC_SYSCALL_KILL    19u
#define TRAP_VEC_SYSCALL_REBOOT  20u /* Kernel/root privileged syscall */

/* ACL permission bitmask */
#define SEC_PERM_READ   0x01u
#define SEC_PERM_WRITE  0x02u
#define SEC_PERM_EXEC   0x04u
#define SEC_PERM_ADMIN  0x08u
#define SEC_PERM_RW     (SEC_PERM_READ | SEC_PERM_WRITE)
#define SEC_PERM_ALL    (SEC_PERM_READ | SEC_PERM_WRITE | SEC_PERM_EXEC | SEC_PERM_ADMIN)

typedef struct {
  os_u32      vector;
  os_s32      pid;
  os_u32      uid;
  OsPrivLevel from_priv;
  os_u32      arg0;
  os_u32      arg1;
  os_u32      epc;
} OsTrapFrame;

typedef os_s32 (*OsTrapHandler)(const OsTrapFrame *frame, void *ctx);

typedef struct {
  os_u8         registered;
  os_u8         kernel_only; /* Requires uid == 0 or OS_PRIV_KERNEL */
  OsTrapKind    kind;
  char          name[OS_NAME_LEN];
  OsTrapHandler handler;
  void         *ctx;
  os_u32        invocations;
} OsTrapVector;

typedef struct {
  os_u8  used;
  os_u32 uid;
  os_u8  allow_mask;
  os_u8  deny_mask;
} OsAclEntry;

typedef struct {
  os_u8      in_use;
  char       name[OS_NAME_LEN];
  os_u32     owner_uid;
  os_u8      owner_perms;
  os_u8      other_perms;
  OsAclEntry entries[OS_MAX_ACL_ENTRIES];
} OsSecObject;

typedef struct {
  os_u32 seq;
  os_u8  is_trap; /* 1 = trap event, 0 = ACL access event */
  os_s32 pid;
  os_u32 uid;
  os_u32 target_id;
  os_u8  allowed;
} OsAuditEvent;

typedef struct {
  OsPrivLevel  current_priv;
  os_u8        irq_enabled;
  OsTrapVector vectors[OS_MAX_TRAP_VECTORS];
  OsSecObject  objects[OS_MAX_ACL_OBJECTS];
  OsAuditEvent audit[OS_MAX_AUDIT_LOG];
  os_u32       audit_head;
  os_u32       audit_count;
  os_u32       audit_seq;

  /* Telemetry */
  os_u32 traps_handled;
  os_u32 syscalls_dispatched;
  os_u32 irqs_handled;
  os_u32 irqs_masked;
  os_u32 exceptions_raised;
  os_u32 mode_switches;
  os_u32 access_allowed;
  os_u32 access_denied;
} OsTrapProtect;

void   trap_protect_init(OsTrapProtect *tp);
void   trap_set_irq_enabled(OsTrapProtect *tp, os_u8 enabled);
os_s32 trap_register(OsTrapProtect *tp, os_u32 vector, OsTrapKind kind,
                     const char *name, os_u8 kernel_only,
                     OsTrapHandler handler, void *ctx);
os_s32 trap_dispatch(OsTrapProtect *tp, const OsTrapFrame *frame, os_s32 *ret_out);

/* Protection & ACL API */
os_s32 sec_create_object(OsTrapProtect *tp, const char *name,
                         os_u32 owner_uid, os_u8 owner_perms, os_u8 other_perms);
os_s32 sec_acl_grant(OsTrapProtect *tp, os_s32 obj_id, os_u32 uid, os_u8 perm_mask);
os_s32 sec_acl_deny(OsTrapProtect *tp, os_s32 obj_id, os_u32 uid, os_u8 perm_mask);
os_s32 sec_acl_revoke(OsTrapProtect *tp, os_s32 obj_id, os_u32 uid, os_u8 perm_mask);
os_s32 sec_check_access(OsTrapProtect *tp, os_s32 obj_id, os_s32 pid,
                        os_u32 uid, OsPrivLevel priv, os_u8 requested_perms);

#endif /* OS_MOD10_TRAP_PROTECT_H */
