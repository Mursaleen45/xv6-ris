#include "os/os_system.h"

static os_s32
sys_timer_hook(const OsTrapFrame *frame, void *ctx)
{
  (void)frame;
  if (ctx) {
    OsSystem *sys = (OsSystem *)ctx;
    sys->timer_irqs++;
  }
  return OS_OK;
}

void
os_system_init(OsSystem *sys)
{
  if (!sys) {
    return;
  }
  os_zero(sys, sizeof(*sys));

  proc_table_init(&sys->procs);
  sched_init(&sys->sched, SCHED_MLFQ, 2, 6);
  mutex_init(&sys->sys_mutex, "kernel_mtx");
  sem_init(&sys->sys_sem, "io_sem", 2, 4);
  rwlock_init(&sys->sys_rwlock, "fs_rwlock", 1);
  bbuf_init(&sys->sys_bbuf, 4);

  const os_u32 total_res[3] = { 10, 5, 7 };
  banker_init(&sys->banker, 3, 3, total_res);
  wfg_init(&sys->wfg, 4);

  mem_contig_init(&sys->mem_contig, 65536, MEM_BEST_FIT);
  buddy_init(&sys->mem_buddy, 256, 8); /* 64KB buddy pool */
  vmem_init(&sys->vmem, 16, 4, 4, PAGE_REPL_LRU);
  fs_format(&sys->fs);
  ipc_init(&sys->ipc);
  trap_protect_init(&sys->trap_sec);
  trap_register(&sys->trap_sec, TRAP_VEC_TIMER_IRQ, TRAP_KIND_IRQ,
                "sys_timer", 0, sys_timer_hook, sys);

  sys->booted = 1;
}

os_s32
os_system_run_integrated(OsSystem *sys, OsIntegratedReport *report)
{
  if (!sys || !report) {
    return OS_ERR_INVALID;
  }
  os_zero(report, sizeof(*report));
  os_system_init(sys);

  /* --- Module 01 + 05: Create init + 3 worker procs and allocate memory --- */
  os_s32 p_init = proc_create(&sys->procs, "init", 0, 0, 2, 0);
  os_s32 p_web  = proc_create(&sys->procs, "httpd", p_init, 0, 5, 1);
  os_s32 p_db   = proc_create(&sys->procs, "dbms", p_init, 1, 6, 2);
  os_s32 p_log  = proc_create(&sys->procs, "logger", p_init, 2, 3, 3);

  os_u32 m1 = 0, m2 = 0, m3 = 0, b1 = 0, b2 = 0;
  mem_contig_alloc(&sys->mem_contig, p_web, 8192, &m1);
  mem_contig_alloc(&sys->mem_contig, p_db, 16384, &m2);
  mem_contig_alloc(&sys->mem_contig, p_log, 4096, &m3);
  mem_contig_free(&sys->mem_contig, m1);

  buddy_alloc(&sys->mem_buddy, 1000, &b1);
  buddy_alloc(&sys->mem_buddy, 2000, &b2);
  buddy_free(&sys->mem_buddy, b1);
  buddy_free(&sys->mem_buddy, b2);

  /* --- Module 02 + 10: Schedule procs while firing timer traps --- */
  for (os_u32 t = 0; t < 30; t++) {
    OsTrapFrame tf;
    os_zero(&tf, sizeof(tf));
    tf.vector    = TRAP_VEC_TIMER_IRQ;
    tf.pid       = (sys->sched.current_pid > 0) ? sys->sched.current_pid : p_init;
    tf.uid       = 0;
    tf.from_priv = OS_PRIV_USER;
    trap_dispatch(&sys->trap_sec, &tf, 0);
    sched_tick(&sys->sched, &sys->procs);
    if (proc_count_by_state(&sys->procs, PROC_ZOMBIE) >= 4) {
      break;
    }
  }
  SchedMetrics sm;
  sched_compute_metrics(&sys->sched, &sys->procs, &sm);
  report->procs_completed = sm.completed_procs;
  report->sched_ticks     = sm.total_ticks;

  /* --- Module 03: Bounded Producer-Consumer synchronization --- */
  for (os_u32 item = 100; item < 104; item++) {
    bbuf_produce(&sys->sys_bbuf, p_web, item, 0);
  }
  for (os_u32 k = 0; k < 4; k++) {
    os_u32 out_item = 0;
    if (bbuf_consume(&sys->sys_bbuf, p_log, &out_item, 0) == OS_OK) {
      report->bbuf_items_transferred++;
    }
  }

  /* --- Module 04: Banker's Avoidance + Wait-For Graph Detection/Recovery --- */
  const os_u32 max0[3] = { 7, 5, 3 }, alloc0[3] = { 0, 1, 0 };
  const os_u32 max1[3] = { 3, 2, 2 }, alloc1[3] = { 2, 0, 0 };
  const os_u32 max2[3] = { 9, 0, 2 }, alloc2[3] = { 3, 0, 2 };
  banker_set_process(&sys->banker, 0, max0, alloc0);
  banker_set_process(&sys->banker, 1, max1, alloc1);
  banker_set_process(&sys->banker, 2, max2, alloc2);

  const os_u32 safe_req[3]   = { 1, 0, 2 };
  const os_u32 unsafe_req[3] = { 4, 3, 0 };
  banker_request(&sys->banker, 1, safe_req);
  banker_request(&sys->banker, 0, unsafe_req);
  report->banker_safe_grants    = sys->banker.requests_granted;
  report->banker_unsafe_denials = sys->banker.requests_denied_unsafe;

  wfg_add_edge(&sys->wfg, 0, 1);
  wfg_add_edge(&sys->wfg, 1, 2);
  wfg_add_edge(&sys->wfg, 2, 0);
  const os_u32 prios[4] = { 1, 2, 5, 3 };
  if (wfg_recover_victim(&sys->wfg, prios) >= 0) {
    report->wfg_deadlocks_recovered = sys->wfg.recoveries_done;
  }

  /* --- Module 05 stats --- */
  MemStats ms;
  mem_contig_stats(&sys->mem_contig, &ms);
  report->contig_ext_frag_x100 = ms.ext_frag_x100;
  report->buddy_merges         = sys->mem_buddy.merges;

  /* --- Module 06: Virtual Memory & TLB trace --- */
  const os_u32 trace[12]  = { 0, 1, 2, 3, 0, 1, 4, 0, 1, 2, 3, 4 };
  const os_u8  writes[12] = { 0, 1, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0 };
  vmem_run_trace(&sys->vmem, trace, writes, 12);
  report->vm_page_faults       = sys->vmem.page_faults;
  report->vm_tlb_hit_rate_x100 = vmem_tlb_hit_rate_x100(&sys->vmem);

  /* --- Module 07: File System directory + file R/W --- */
  fs_mkdir(&sys->fs, "/var");
  os_s32 fd = fs_open(&sys->fs, "/var/boot.log", FS_O_RDWR | FS_O_CREATE);
  const char msg[] = "xv6-os-10mod-ready";
  fs_write(&sys->fs, fd, msg, 18);
  fs_seek(&sys->fs, fd, 0);
  char rbuf[24];
  os_zero(rbuf, sizeof(rbuf));
  os_s32 nread = fs_read(&sys->fs, fd, rbuf, 18);
  fs_close(&sys->fs, fd);
  if (nread == 18 && os_strcmp(rbuf, msg) == 0) {
    report->fs_bytes_verified = 18;
  }

  /* --- Module 08: Disk I/O Scheduling (SSTF) --- */
  const os_u32 disk_reqs[8] = { 98, 183, 37, 122, 14, 124, 65, 67 };
  disk_schedule(DISK_SSTF, 200, 53, 1, disk_reqs, 8, &sys->last_disk);
  report->disk_sstf_seek = sys->last_disk.total_seek;

  /* --- Module 09: IPC Pipe + Message Queue + Shared Memory --- */
  os_s32 pid_pipe = ipc_pipe_create(&sys->ipc);
  ipc_pipe_write(&sys->ipc, pid_pipe, "SYNC-OK", 7);
  char pbuf[16];
  os_zero(pbuf, sizeof(pbuf));
  os_s32 pr = ipc_pipe_read(&sys->ipc, pid_pipe, pbuf, 7);

  os_s32 mq = ipc_mq_create(&sys->ipc, 0x101, "events");
  ipc_mq_send(&sys->ipc, mq, p_web, 1, 2, "evt-low", 7);
  ipc_mq_send(&sys->ipc, mq, p_db, 1, 0, "evt-hi", 6);
  OsIpcMsg recvm;
  ipc_mq_recv(&sys->ipc, mq, 0, &recvm);

  os_s32 shm = ipc_shm_create(&sys->ipc, 0x202, "shared", 64);
  ipc_shm_attach(&sys->ipc, shm, p_web, 0);
  ipc_shm_attach(&sys->ipc, shm, p_db, 1);
  ipc_shm_write(&sys->ipc, shm, p_web, 0, "DATA", 4);
  char sbuf[8];
  ipc_shm_read(&sys->ipc, shm, p_db, 0, sbuf, 4);
  report->ipc_bytes_and_msgs = (pr > 0 ? (os_u32)pr : 0) + recvm.len + 4u;

  /* --- Module 10: Protection / ACL & Privileged Syscall Gate --- */
  os_s32 obj = sec_create_object(&sys->trap_sec, "/etc/shadow", 0, SEC_PERM_RW, 0);
  sec_check_access(&sys->trap_sec, obj, p_web, 1000, OS_PRIV_USER, SEC_PERM_READ);
  sec_acl_grant(&sys->trap_sec, obj, 1000, SEC_PERM_READ);
  sec_check_access(&sys->trap_sec, obj, p_web, 1000, OS_PRIV_USER, SEC_PERM_READ);

  OsTrapFrame rf;
  os_zero(&rf, sizeof(rf));
  rf.vector    = TRAP_VEC_SYSCALL_REBOOT;
  rf.pid       = p_web;
  rf.uid       = 1000;
  rf.from_priv = OS_PRIV_USER;
  trap_dispatch(&sys->trap_sec, &rf, 0); /* Denied! */

  report->traps_handled        = sys->trap_sec.traps_handled;
  report->acl_denials_enforced = sys->trap_sec.access_denied;

  return OS_OK;
}
