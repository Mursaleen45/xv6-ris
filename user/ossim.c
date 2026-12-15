#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"
#include "os/os_system.h"

/* Static instances avoid overflowing xv6's 4KB user stack */
static OsSystem        g_sys;
static OsProcTable     g_pt;
static OsScheduler     g_sc;
static OsContigAlloc   g_ca;
static OsBuddyAlloc    g_ba;
static OsVMem          g_vm;
static OsFileSystem    g_fs;
static OsIpcManager    g_ipc;
static OsTrapProtect   g_tp;
static OsBanker        g_bk;
static OsWaitForGraph  g_wfg;
static OsBoundedBuf    g_bb;
static OsRWLock        g_rw;
static DiskSchedResult g_disk;

static void
print_x100(os_u32 val_x100)
{
  os_u32 whole = val_x100 / 100u;
  os_u32 frac  = val_x100 % 100u;
  if (frac < 10) {
    printf("%u.0%u", whole, frac);
  } else {
    printf("%u.%u", whole, frac);
  }
}

static void
demo_scheduler(void)
{
  printf("\n=== Modules 01 & 02: Process Lifecycle & CPU Scheduling Comparison ===\n");
  const SchedPolicy policies[6] = {
    SCHED_FCFS, SCHED_SJF, SCHED_SRTF, SCHED_RR, SCHED_PRIORITY, SCHED_MLFQ
  };

  for (os_u32 i = 0; i < 6; i++) {
    proc_table_init(&g_pt);
    proc_create(&g_pt, "p1", 0, 0, 8, 3);
    proc_create(&g_pt, "p2", 0, 1, 4, 1);
    proc_create(&g_pt, "p3", 0, 2, 9, 4);
    proc_create(&g_pt, "p4", 0, 3, 5, 2);

    sched_init(&g_sc, policies[i], 2, 6);
    sched_run_all(&g_sc, &g_pt, 200);

    SchedMetrics m;
    sched_compute_metrics(&g_sc, &g_pt, &m);
    printf("  [%s] Ticks=%u CtxSw=%u AvgWait=",
           sched_policy_name(policies[i]), m.total_ticks, m.context_switches);
    print_x100(m.avg_wait_x100);
    printf(" AvgTAT=");
    print_x100(m.avg_turnaround_x100);
    printf(" AvgResp=");
    print_x100(m.avg_response_x100);
    printf(" Util=");
    print_x100(m.cpu_util_x100);
    printf("%%\n");
  }
}

static void
demo_sync_deadlock(void)
{
  printf("\n=== Modules 03 & 04: Synchronization & Deadlock Avoidance/Detection ===\n");

  bbuf_init(&g_bb, 4);
  for (os_u32 i = 1; i <= 4; i++) {
    bbuf_produce(&g_bb, 1, i * 10u, 0);
  }
  os_u32 sum = 0;
  for (os_u32 i = 0; i < 4; i++) {
    os_u32 item = 0;
    if (bbuf_consume(&g_bb, 2, &item, 0) == OS_OK) {
      sum += item;
    }
  }
  rwlock_init(&g_rw, "db_rw", 1);
  rwlock_rdlock(&g_rw, 1, 0);
  rwlock_rdlock(&g_rw, 2, 0);
  os_s32 wr_wait = rwlock_wrlock(&g_rw, 3, 0);
  rwlock_rdunlock(&g_rw, 0, 0);
  os_s32 woken_w = 0;
  rwlock_rdunlock(&g_rw, 0, &woken_w);
  rwlock_wrunlock(&g_rw, 3, 0, 0);
  printf("  Prod-Cons Sum=%u (Produced=%u Consumed=%u) | RWLock WriterBlocked=%s WokenPID=%d\n",
         sum, g_bb.produced, g_bb.consumed,
         (wr_wait == OS_ERR_WOULDBLOCK) ? "YES" : "NO", woken_w);

  const os_u32 total[3] = { 10, 5, 7 };
  banker_init(&g_bk, 5, 3, total);
  const os_u32 m0[3] = { 7, 5, 3 }, a0[3] = { 0, 1, 0 };
  const os_u32 m1[3] = { 3, 2, 2 }, a1[3] = { 2, 0, 0 };
  const os_u32 m2[3] = { 9, 0, 2 }, a2[3] = { 3, 0, 2 };
  const os_u32 m3[3] = { 2, 2, 2 }, a3[3] = { 2, 1, 1 };
  const os_u32 m4[3] = { 4, 3, 3 }, a4[3] = { 0, 0, 2 };
  banker_set_process(&g_bk, 0, m0, a0);
  banker_set_process(&g_bk, 1, m1, a1);
  banker_set_process(&g_bk, 2, m2, a2);
  banker_set_process(&g_bk, 3, m3, a3);
  banker_set_process(&g_bk, 4, m4, a4);

  os_u32 seq[OS_BANKER_MAX_PROCS];
  os_u32 slen = 0;
  os_u8  safe = banker_is_safe(&g_bk, seq, &slen);
  printf("  Banker Safe=%s Sequence: ", safe ? "YES" : "NO");
  for (os_u32 i = 0; i < slen; i++) {
    printf("P%u%s", seq[i], (i + 1u < slen) ? "->" : "");
  }
  const os_u32 r_safe[3]   = { 1, 0, 2 };
  const os_u32 r_unsafe[3] = { 0, 2, 0 };
  os_s32 g1 = banker_request(&g_bk, 1, r_safe);
  os_s32 g2 = banker_request(&g_bk, 0, r_unsafe);
  printf(" | P1(1,0,2)=%s P0(0,2,0)=%s\n",
         (g1 == OS_OK) ? "GRANTED" : "DENIED",
         (g2 == OS_OK) ? "GRANTED" : "DENIED");

  wfg_init(&g_wfg, 4);
  wfg_add_edge(&g_wfg, 0, 1);
  wfg_add_edge(&g_wfg, 1, 2);
  wfg_add_edge(&g_wfg, 2, 0);
  const os_u32 prios[4] = { 1, 2, 6, 3 };
  os_s32 victim         = wfg_recover_victim(&g_wfg, prios);
  printf("  Wait-For Graph Deadlock Detected -> Victim P%d Terminated | CycleAfter=%s\n",
         victim, wfg_detect_cycle(&g_wfg, 0, 0) ? "YES" : "NO");
}

static void
demo_memory_vmem(void)
{
  printf("\n=== Modules 05 & 06: Memory Allocators & Virtual Memory / TLB ===\n");
  const MemFitPolicy fits[3] = { MEM_FIRST_FIT, MEM_BEST_FIT, MEM_WORST_FIT };
  for (os_u32 i = 0; i < 3; i++) {
    mem_contig_init(&g_ca, 1024, fits[i]);
    os_u32 a = 0, b = 0, c = 0, d = 0, e = 0;
    mem_contig_alloc(&g_ca, 1, 200, &a);
    mem_contig_alloc(&g_ca, 2, 100, &b);
    mem_contig_alloc(&g_ca, 3, 300, &c);
    mem_contig_free(&g_ca, a);
    mem_contig_free(&g_ca, c);
    mem_contig_alloc(&g_ca, 4, 150, &d);
    mem_contig_alloc(&g_ca, 5, 180, &e);
    MemStats ms;
    mem_contig_stats(&g_ca, &ms);
    printf("  [%s] Used=%uB Free=%uB LargestHole=%uB ExtFrag=",
           mem_fit_policy_name(fits[i]), ms.used_bytes, ms.free_bytes,
           ms.largest_free_block);
    print_x100(ms.ext_frag_x100);
    printf("%%\n");
  }

  buddy_init(&g_ba, 256, 8);
  os_u32 p1 = 0, p2 = 0, p3 = 0;
  buddy_alloc(&g_ba, 300, &p1);
  buddy_alloc(&g_ba, 1000, &p2);
  buddy_alloc(&g_ba, 512, &p3);
  os_u32 frag = buddy_internal_frag_bytes(&g_ba);
  buddy_free(&g_ba, p1);
  buddy_free(&g_ba, p2);
  buddy_free(&g_ba, p3);
  printf("  [Buddy 64KB] Splits=%u Merges=%u PeakIntFrag=%uB RootRestored=%u\n",
         g_ba.splits, g_ba.merges, frag, buddy_free_blocks_at_order(&g_ba, 8));

  /* Belady's classic reference string */
  const os_u32 ref[12] = { 1, 2, 3, 4, 1, 2, 5, 1, 2, 3, 4, 5 };
  const PageReplPolicy vpol[4] = {
    PAGE_REPL_FIFO, PAGE_REPL_LRU, PAGE_REPL_CLOCK, PAGE_REPL_OPTIMAL
  };
  for (os_u32 i = 0; i < 4; i++) {
    vmem_init(&g_vm, 16, 3, 4, vpol[i]);
    vmem_run_trace(&g_vm, ref, 0, 12);
    printf("  [VM 3-Frame %s] Faults=%u Evict=%u TLBHit=",
           vmem_policy_name(vpol[i]), g_vm.page_faults, g_vm.evictions);
    print_x100(vmem_tlb_hit_rate_x100(&g_vm));
    printf("%%\n");
  }
  vmem_init(&g_vm, 16, 4, 4, PAGE_REPL_FIFO);
  vmem_run_trace(&g_vm, ref, 0, 12);
  printf("  [Belady Anomaly Check] FIFO 4-Frame Faults=%u (vs 3-Frame=9)\n",
         g_vm.page_faults);
}

static void
demo_fs_disk_ipc_trap(void)
{
  printf("\n=== Modules 07-10: File System, Disk I/O, IPC & Trap/ACL Security ===\n");

  /* Module 07 */
  fs_format(&g_fs);
  fs_mkdir(&g_fs, "/docs");
  os_s32 fd = fs_open(&g_fs, "/docs/os.txt", FS_O_RDWR | FS_O_CREATE);
  char payload[450];
  for (os_u32 i = 0; i < 450; i++) {
    payload[i] = (char)('A' + (i % 26));
  }
  os_s32 nw = fs_write(&g_fs, fd, payload, 450);
  fs_close(&g_fs, fd);
  FsStat st;
  fs_stat(&g_fs, "/docs/os.txt", &st);
  printf("  [Mod 07 FS] Wrote=%dB Inode=%u BlocksUsed=%u (Direct+Indirect) FreeBlks=%u\n",
         nw, st.ino, st.blocks_used, g_fs.sb.free_blocks);

  /* Module 08 */
  const os_u32 reqs[8] = { 98, 183, 37, 122, 14, 124, 65, 67 };
  const DiskSchedAlgo dalgos[6] = {
    DISK_FCFS, DISK_SSTF, DISK_SCAN, DISK_CSCAN, DISK_LOOK, DISK_CLOOK
  };
  printf("  [Mod 08 Disk Head=53, Max=200] Total Seek: ");
  for (os_u32 i = 0; i < 6; i++) {
    disk_schedule(dalgos[i], 200, 53, 1, reqs, 8, &g_disk);
    printf("%s=%u%s", disk_algo_name(dalgos[i]), g_disk.total_seek,
           (i + 1u < 6) ? " " : "\n");
  }

  /* Module 09 */
  ipc_init(&g_ipc);
  os_s32 pid = ipc_pipe_create(&g_ipc);
  ipc_pipe_write(&g_ipc, pid, "PIPE-MSG", 8);
  char pbuf[16];
  os_zero(pbuf, sizeof(pbuf));
  ipc_pipe_read(&g_ipc, pid, pbuf, 8);
  os_s32 mq = ipc_mq_create(&g_ipc, 10, "alerts");
  ipc_mq_send(&g_ipc, mq, 1, 1, 5, "low", 3);
  ipc_mq_send(&g_ipc, mq, 2, 1, 0, "URGENT", 6);
  OsIpcMsg msg;
  ipc_mq_recv(&g_ipc, mq, 0, &msg);
  os_s32 shm = ipc_shm_create(&g_ipc, 20, "buf", 64);
  ipc_shm_attach(&g_ipc, shm, 1, 0);
  ipc_shm_attach(&g_ipc, shm, 2, 1);
  ipc_shm_write(&g_ipc, shm, 1, 0, "SHM-OK", 6);
  os_s32 ro_denied = ipc_shm_write(&g_ipc, shm, 2, 0, "NO", 2);
  printf("  [Mod 09 IPC] Pipe='%s' MQTopPrio=%u ShmROWriteDenied=%s\n",
         pbuf, msg.priority, (ro_denied == OS_ERR_PERM) ? "YES" : "NO");

  /* Module 10 */
  trap_protect_init(&g_tp);
  os_s32 obj = sec_create_object(&g_tp, "/etc/keys", 0, SEC_PERM_RW, 0);
  os_s32 d1  = sec_check_access(&g_tp, obj, 5, 1000, OS_PRIV_USER, SEC_PERM_READ);
  sec_acl_grant(&g_tp, obj, 1000, SEC_PERM_READ);
  os_s32 a1  = sec_check_access(&g_tp, obj, 5, 1000, OS_PRIV_USER, SEC_PERM_READ);
  OsTrapFrame tf;
  os_zero(&tf, sizeof(tf));
  tf.vector    = TRAP_VEC_SYSCALL_GETPID;
  tf.pid       = 42;
  tf.uid       = 1000;
  tf.from_priv = OS_PRIV_USER;
  os_s32 ret   = 0;
  trap_dispatch(&g_tp, &tf, &ret);
  printf("  [Mod 10 Trap/ACL] SyscallGetPid=%d ModeSw=%u ACLBefore=%s ACLAfter=%s\n",
         ret, g_tp.mode_switches,
         (d1 == OS_ERR_PERM) ? "DENY" : "ALLOW",
         (a1 == OS_OK) ? "ALLOW" : "DENY");
}

static void
demo_integrated(void)
{
  printf("\n=== Unified 10-Module Operating System Integrated Run ===\n");
  OsIntegratedReport rep;
  os_system_run_integrated(&g_sys, &rep);
  printf("  Mod 01-02 Procs/Sched : Completed=%u Ticks=%u\n",
         rep.procs_completed, rep.sched_ticks);
  printf("  Mod 03    Sync        : BoundedBuf Transferred=%u items\n",
         rep.bbuf_items_transferred);
  printf("  Mod 04    Deadlock    : BankerGranted=%u UnsafeDenied=%u WFGRecovered=%u\n",
         rep.banker_safe_grants, rep.banker_unsafe_denials,
         rep.wfg_deadlocks_recovered);
  printf("  Mod 05    MemAlloc    : ContigExtFrag=");
  print_x100(rep.contig_ext_frag_x100);
  printf("%% BuddyMerges=%u\n", rep.buddy_merges);
  printf("  Mod 06    VMem/TLB    : PageFaults=%u TLBHitRate=", rep.vm_page_faults);
  print_x100(rep.vm_tlb_hit_rate_x100);
  printf("%%\n");
  printf("  Mod 07    FileSystem  : Verified=%u bytes\n", rep.fs_bytes_verified);
  printf("  Mod 08    Disk I/O    : SSTF TotalSeek=%u cylinders\n", rep.disk_sstf_seek);
  printf("  Mod 09    IPC         : Pipe+MQ+SHM=%u bytes transferred\n",
         rep.ipc_bytes_and_msgs);
  printf("  Mod 10    Trap/ACL    : TrapsHandled=%u DenialsEnforced=%u\n",
         rep.traps_handled, rep.acl_denials_enforced);
}

int
main(int argc, char *argv[])
{
  if (argc < 2 || strcmp(argv[1], "all") == 0) {
    demo_scheduler();
    demo_sync_deadlock();
    demo_memory_vmem();
    demo_fs_disk_ipc_trap();
    demo_integrated();
    exit(0);
  }

  if (strcmp(argv[1], "sched") == 0) {
    demo_scheduler();
  } else if (strcmp(argv[1], "sync") == 0 || strcmp(argv[1], "deadlock") == 0) {
    demo_sync_deadlock();
  } else if (strcmp(argv[1], "mem") == 0 || strcmp(argv[1], "vmem") == 0) {
    demo_memory_vmem();
  } else if (strcmp(argv[1], "fs") == 0 || strcmp(argv[1], "disk") == 0 ||
             strcmp(argv[1], "ipc") == 0 || strcmp(argv[1], "trap") == 0) {
    demo_fs_disk_ipc_trap();
  } else if (strcmp(argv[1], "integrated") == 0) {
    demo_integrated();
  } else {
    printf("Usage: ossim <sched | sync | deadlock | mem | vmem | fs | disk | ipc | trap | integrated | all>\n");
    exit(1);
  }

  exit(0);
}
