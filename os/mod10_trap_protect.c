#include "os/mod10_trap_protect.h"

static void
log_audit(OsTrapProtect *tp, os_u8 is_trap, os_s32 pid, os_u32 uid,
          os_u32 target_id, os_u8 allowed)
{
  OsAuditEvent *e = &tp->audit[tp->audit_head];
  e->seq          = ++tp->audit_seq;
  e->is_trap      = is_trap;
  e->pid          = pid;
  e->uid          = uid;
  e->target_id    = target_id;
  e->allowed      = allowed;
  tp->audit_head  = (tp->audit_head + 1u) % OS_MAX_AUDIT_LOG;
  if (tp->audit_count < OS_MAX_AUDIT_LOG) {
    tp->audit_count++;
  }
}

static os_s32
default_timer_handler(const OsTrapFrame *frame, void *ctx)
{
  (void)frame;
  if (ctx) {
    os_u32 *ticks = (os_u32 *)ctx;
    (*ticks)++;
  }
  return OS_OK;
}

static os_s32
default_getpid_handler(const OsTrapFrame *frame, void *ctx)
{
  (void)ctx;
  return frame ? frame->pid : OS_ERR_INVALID;
}

static os_s32
default_reboot_handler(const OsTrapFrame *frame, void *ctx)
{
  (void)frame;
  (void)ctx;
  return OS_OK;
}

void
trap_protect_init(OsTrapProtect *tp)
{
  if (!tp) {
    return;
  }
  os_zero(tp, sizeof(*tp));
  tp->current_priv = OS_PRIV_USER;
  tp->irq_enabled  = 1;

  /* Register built-in default kernel trap handlers */
  trap_register(tp, TRAP_VEC_TIMER_IRQ, TRAP_KIND_IRQ, "timer_irq", 0,
                default_timer_handler, 0);
  trap_register(tp, TRAP_VEC_SYSCALL_GETPID, TRAP_KIND_SYSCALL, "sys_getpid", 0,
                default_getpid_handler, 0);
  trap_register(tp, TRAP_VEC_SYSCALL_REBOOT, TRAP_KIND_SYSCALL, "sys_reboot", 1,
                default_reboot_handler, 0);
}

void
trap_set_irq_enabled(OsTrapProtect *tp, os_u8 enabled)
{
  if (!tp) {
    return;
  }
  tp->irq_enabled = enabled ? 1u : 0u;
}

os_s32
trap_register(OsTrapProtect *tp, os_u32 vector, OsTrapKind kind,
              const char *name, os_u8 kernel_only,
              OsTrapHandler handler, void *ctx)
{
  if (!tp || vector >= OS_MAX_TRAP_VECTORS || kind == TRAP_KIND_NONE) {
    return OS_ERR_INVALID;
  }
  OsTrapVector *v = &tp->vectors[vector];
  v->registered   = 1;
  v->kernel_only  = kernel_only ? 1u : 0u;
  v->kind         = kind;
  os_strcpy(v->name, name ? name : "trap", OS_NAME_LEN);
  v->handler      = handler;
  v->ctx          = ctx;
  v->invocations  = 0;
  return OS_OK;
}

os_s32
trap_dispatch(OsTrapProtect *tp, const OsTrapFrame *frame, os_s32 *ret_out)
{
  if (ret_out) {
    *ret_out = 0;
  }
  if (!tp || !frame || frame->vector >= OS_MAX_TRAP_VECTORS) {
    return OS_ERR_INVALID;
  }

  OsTrapVector *v = &tp->vectors[frame->vector];
  if (!v->registered) {
    log_audit(tp, 1, frame->pid, frame->uid, frame->vector, 0);
    return OS_ERR_NOTFOUND;
  }

  /* Hardware IRQs respect interrupt enable mask */
  if (v->kind == TRAP_KIND_IRQ && !tp->irq_enabled) {
    tp->irqs_masked++;
    log_audit(tp, 1, frame->pid, frame->uid, frame->vector, 0);
    return OS_ERR_WOULDBLOCK;
  }

  /* Enforce privilege gate on kernel/root-only syscalls */
  if (v->kernel_only && frame->from_priv != OS_PRIV_KERNEL && frame->uid != 0) {
    tp->access_denied++;
    log_audit(tp, 1, frame->pid, frame->uid, frame->vector, 0);
    return OS_ERR_PERM;
  }

  /* Privilege transition: User -> Kernel */
  OsPrivLevel saved_priv = tp->current_priv;
  if (frame->from_priv == OS_PRIV_USER) {
    tp->current_priv = OS_PRIV_KERNEL;
    tp->mode_switches++;
  }

  os_s32 result = OS_OK;
  if (v->handler) {
    result = v->handler(frame, v->ctx);
  }

  v->invocations++;
  tp->traps_handled++;
  if (v->kind == TRAP_KIND_SYSCALL) {
    tp->syscalls_dispatched++;
  } else if (v->kind == TRAP_KIND_IRQ) {
    tp->irqs_handled++;
  } else if (v->kind == TRAP_KIND_EXCEPTION) {
    tp->exceptions_raised++;
  }

  /* Return to previous privilege ring */
  if (frame->from_priv == OS_PRIV_USER) {
    tp->current_priv = saved_priv;
    tp->mode_switches++;
  }

  log_audit(tp, 1, frame->pid, frame->uid, frame->vector, 1);
  if (ret_out) {
    *ret_out = result;
  }
  return OS_OK;
}

/* ================= Protection & ACL ================= */

os_s32
sec_create_object(OsTrapProtect *tp, const char *name,
                  os_u32 owner_uid, os_u8 owner_perms, os_u8 other_perms)
{
  if (!tp) {
    return OS_ERR_INVALID;
  }
  for (os_u32 i = 0; i < OS_MAX_ACL_OBJECTS; i++) {
    if (!tp->objects[i].in_use) {
      os_zero(&tp->objects[i], sizeof(tp->objects[i]));
      tp->objects[i].in_use      = 1;
      os_strcpy(tp->objects[i].name, name ? name : "obj", OS_NAME_LEN);
      tp->objects[i].owner_uid   = owner_uid;
      tp->objects[i].owner_perms = owner_perms;
      tp->objects[i].other_perms = other_perms;
      return (os_s32)i;
    }
  }
  return OS_ERR_FULL;
}

static OsAclEntry *
find_or_alloc_acl(OsSecObject *obj, os_u32 uid, os_u8 create)
{
  for (os_u32 i = 0; i < OS_MAX_ACL_ENTRIES; i++) {
    if (obj->entries[i].used && obj->entries[i].uid == uid) {
      return &obj->entries[i];
    }
  }
  if (!create) {
    return 0;
  }
  for (os_u32 i = 0; i < OS_MAX_ACL_ENTRIES; i++) {
    if (!obj->entries[i].used) {
      os_zero(&obj->entries[i], sizeof(obj->entries[i]));
      obj->entries[i].used = 1;
      obj->entries[i].uid  = uid;
      return &obj->entries[i];
    }
  }
  return 0;
}

os_s32
sec_acl_grant(OsTrapProtect *tp, os_s32 obj_id, os_u32 uid, os_u8 perm_mask)
{
  if (!tp || obj_id < 0 || (os_u32)obj_id >= OS_MAX_ACL_OBJECTS ||
      !tp->objects[obj_id].in_use) {
    return OS_ERR_INVALID;
  }
  OsAclEntry *e = find_or_alloc_acl(&tp->objects[obj_id], uid, 1);
  if (!e) {
    return OS_ERR_FULL;
  }
  e->allow_mask |= perm_mask;
  e->deny_mask  &= (os_u8)(~perm_mask);
  return OS_OK;
}

os_s32
sec_acl_deny(OsTrapProtect *tp, os_s32 obj_id, os_u32 uid, os_u8 perm_mask)
{
  if (!tp || obj_id < 0 || (os_u32)obj_id >= OS_MAX_ACL_OBJECTS ||
      !tp->objects[obj_id].in_use) {
    return OS_ERR_INVALID;
  }
  OsAclEntry *e = find_or_alloc_acl(&tp->objects[obj_id], uid, 1);
  if (!e) {
    return OS_ERR_FULL;
  }
  e->deny_mask  |= perm_mask;
  e->allow_mask &= (os_u8)(~perm_mask);
  return OS_OK;
}

os_s32
sec_acl_revoke(OsTrapProtect *tp, os_s32 obj_id, os_u32 uid, os_u8 perm_mask)
{
  if (!tp || obj_id < 0 || (os_u32)obj_id >= OS_MAX_ACL_OBJECTS ||
      !tp->objects[obj_id].in_use) {
    return OS_ERR_INVALID;
  }
  OsAclEntry *e = find_or_alloc_acl(&tp->objects[obj_id], uid, 0);
  if (!e) {
    return OS_ERR_NOTFOUND;
  }
  e->allow_mask &= (os_u8)(~perm_mask);
  return OS_OK;
}

os_s32
sec_check_access(OsTrapProtect *tp, os_s32 obj_id, os_s32 pid,
                 os_u32 uid, OsPrivLevel priv, os_u8 requested_perms)
{
  if (!tp || obj_id < 0 || (os_u32)obj_id >= OS_MAX_ACL_OBJECTS ||
      !tp->objects[obj_id].in_use) {
    return OS_ERR_INVALID;
  }

  /* Kernel mode and root (uid 0) bypass discretionary ACL checks */
  if (priv == OS_PRIV_KERNEL || uid == 0) {
    tp->access_allowed++;
    log_audit(tp, 0, pid, uid, (os_u32)obj_id, 1);
    return OS_OK;
  }

  OsSecObject *obj = &tp->objects[obj_id];
  os_u8 eff = (uid == obj->owner_uid) ? obj->owner_perms : obj->other_perms;

  OsAclEntry *e = find_or_alloc_acl(obj, uid, 0);
  if (e) {
    /* Explicit deny always beats allow */
    if ((e->deny_mask & requested_perms) != 0) {
      tp->access_denied++;
      log_audit(tp, 0, pid, uid, (os_u32)obj_id, 0);
      return OS_ERR_PERM;
    }
    eff |= e->allow_mask;
  }

  if ((eff & requested_perms) == requested_perms) {
    tp->access_allowed++;
    log_audit(tp, 0, pid, uid, (os_u32)obj_id, 1);
    return OS_OK;
  }

  tp->access_denied++;
  log_audit(tp, 0, pid, uid, (os_u32)obj_id, 0);
  return OS_ERR_PERM;
}
