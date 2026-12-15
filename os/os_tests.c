#ifdef OS_HOST_TEST
#include <stdio.h>
#define OS_PRINTF printf
#else
#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"
#define OS_PRINTF printf
#endif

#include "os/os_tests.h"
#include "os/os_system.h"

static int g_os_passed = 0;
static int g_os_failed = 0;

#define OS_CHECK(cond, msg)                                                    \
  do {                                                                         \
    if (cond) {                                                                \
      g_os_passed++;                                                           \
    } else {                                                                   \
      g_os_failed++;                                                           \
      OS_PRINTF("  [FAIL] %s\n", msg);                                         \
    }                                                                          \
  } while (0)

/* Static instances keep xv6's 4KB user stack completely safe */
static OsProcTable     t_pt;
static OsScheduler     t_sc;
static OsMutex         t_mtx;
static OsSemaphore     t_sem;
static OsCondVar       t_cv;
static OsRWLock        t_rw;
static OsBoundedBuf    t_bb;
static OsBanker        t_bk;
static OsWaitForGraph  t_wfg;
static OsContigAlloc   t_ca;
static OsBuddyAlloc    t_ba;
static OsVMem          t_vm;
static OsFileSystem    t_fs;
static DiskSchedResult t_disk;
static OsIpcManager    t_ipc;
static OsTrapProtect   t_tp;
static OsSystem        t_sys;

/* ================= Module 01: Process & PCB ================= */
static void
test_mod01_process(void)
{
  int before = g_os_failed;
  proc_table_init(&t_pt);

  os_s32 p1 = proc_create(&t_pt, "init", 0, 0, 10, 0);
  os_s32 p2 = proc_create(&t_pt, "worker", p1, 2, 6, 3);
  OS_CHECK(p1 == 1 && p2 == 2, "Mod01: sequential PIDs assigned");
  OS_CHECK(proc_count_by_state(&t_pt, PROC_NEW) == 2, "Mod01: new procs start in NEW");

  OS_CHECK(proc_admit(&t_pt, p2) == OS_OK, "Mod01: admit NEW->READY");
  OS_CHECK(proc_dispatch(&t_pt, p2, 5) == OS_OK, "Mod01: dispatch READY->RUNNING");
  OsPCB *pcb2 = proc_find(&t_pt, p2);
  OS_CHECK(pcb2 && pcb2->response_time == 3 && pcb2->context_switches == 1,
           "Mod01: response time and ctx switch recorded");

  /* Block and wake up */
  OS_CHECK(proc_block(&t_pt, p2, 77) == OS_OK, "Mod01: block RUNNING->BLOCKED");
  OS_CHECK(proc_wakeup(&t_pt, 77) == 1 && pcb2->state == PROC_READY,
           "Mod01: wakeup restores BLOCKED->READY");

  /* Fork child from p2, exit p2 -> child reparented to init (PID 1) */
  os_s32 p3 = proc_fork(&t_pt, p2, "grandchild");
  OS_CHECK(p3 == 3 && proc_find(&t_pt, p3)->ppid == p2,
           "Mod01: fork inherits parent PID");
  OS_CHECK(proc_exit(&t_pt, p2, 42, 12) == OS_OK, "Mod01: exit transitions to ZOMBIE");
  OS_CHECK(proc_find(&t_pt, p3)->ppid == 1 && t_pt.orphans_reparented == 1,
           "Mod01: orphan child reparented to init (PID 1)");

  /* Parent p1 reaps zombie p2 */
  os_s32 reaped_pid = 0, code = 0;
  OS_CHECK(proc_wait(&t_pt, p1, &reaped_pid, &code) == OS_OK, "Mod01: wait reaps ZOMBIE");
  OS_CHECK(reaped_pid == p2 && code == 42 && proc_find(&t_pt, p2)->state == PROC_TERMINATED,
           "Mod01: reaped exit code and TERMINATED state");

  OS_PRINTF("[Module 01 - Process & PCB]       %s\n",
            (g_os_failed == before) ? "PASS" : "FAIL");
}

/* ================= Module 02: CPU Scheduler ================= */
static void
setup_sched_workload(OsProcTable *pt)
{
  proc_table_init(pt);
  proc_create(pt, "p1", 0, 0, 8, 3);
  proc_create(pt, "p2", 0, 1, 4, 1);
  proc_create(pt, "p3", 0, 2, 9, 4);
  proc_create(pt, "p4", 0, 3, 5, 2);
}

static void
test_mod02_scheduler(void)
{
  int before = g_os_failed;
  SchedMetrics m_fcfs, m_sjf, m_srtf, m_rr, m_prio, m_mlfq;

  /* FCFS */
  setup_sched_workload(&t_pt);
  sched_init(&t_sc, SCHED_FCFS, 2, 6);
  sched_run_all(&t_sc, &t_pt, 100);
  sched_compute_metrics(&t_sc, &t_pt, &m_fcfs);
  OS_CHECK(m_fcfs.completed_procs == 4 && m_fcfs.total_ticks == 26,
           "Mod02: FCFS completes all 4 procs in 26 ticks");
  OS_CHECK(m_fcfs.cpu_util_x100 == 10000, "Mod02: FCFS 100% CPU utilization");

  /* SJF */
  setup_sched_workload(&t_pt);
  sched_init(&t_sc, SCHED_SJF, 2, 6);
  sched_run_all(&t_sc, &t_pt, 100);
  sched_compute_metrics(&t_sc, &t_pt, &m_sjf);
  OS_CHECK(m_sjf.completed_procs == 4 && m_sjf.avg_wait_x100 <= m_fcfs.avg_wait_x100,
           "Mod02: SJF avg wait <= FCFS avg wait");

  /* SRTF achieves lowest avg wait */
  setup_sched_workload(&t_pt);
  sched_init(&t_sc, SCHED_SRTF, 2, 6);
  sched_run_all(&t_sc, &t_pt, 100);
  sched_compute_metrics(&t_sc, &t_pt, &m_srtf);
  OS_CHECK(m_srtf.completed_procs == 4 && m_srtf.avg_wait_x100 == 650,
           "Mod02: SRTF exact textbook avg wait = 6.50");

  /* Round-Robin */
  setup_sched_workload(&t_pt);
  sched_init(&t_sc, SCHED_RR, 2, 6);
  sched_run_all(&t_sc, &t_pt, 100);
  sched_compute_metrics(&t_sc, &t_pt, &m_rr);
  OS_CHECK(m_rr.completed_procs == 4 && m_rr.avg_response_x100 < m_fcfs.avg_response_x100,
           "Mod02: RR improves response time over FCFS");

  /* Priority + Aging prevents starvation */
  proc_table_init(&t_pt);
  proc_create(&t_pt, "low", 0, 0, 3, 7);
  proc_create(&t_pt, "hi1", 0, 0, 5, 1);
  proc_create(&t_pt, "hi2", 0, 2, 5, 1);
  sched_init(&t_sc, SCHED_PRIORITY, 2, 3);
  sched_run_all(&t_sc, &t_pt, 100);
  sched_compute_metrics(&t_sc, &t_pt, &m_prio);
  OS_CHECK(m_prio.completed_procs == 3 && m_prio.aging_boosts > 0,
           "Mod02: Priority aging boosts low-priority process");

  /* MLFQ */
  setup_sched_workload(&t_pt);
  sched_init(&t_sc, SCHED_MLFQ, 2, 6);
  sched_run_all(&t_sc, &t_pt, 100);
  sched_compute_metrics(&t_sc, &t_pt, &m_mlfq);
  OS_CHECK(m_mlfq.completed_procs == 4 && m_mlfq.total_ticks == 26,
           "Mod02: MLFQ finishes workload in 26 ticks");

  OS_PRINTF("[Module 02 - CPU Scheduler]       %s\n",
            (g_os_failed == before) ? "PASS" : "FAIL");
}

/* ================= Module 03: Synchronization ================= */
static void
test_mod03_sync(void)
{
  int before = g_os_failed;
  proc_table_init(&t_pt);
  os_s32 p1 = proc_create(&t_pt, "t1", 0, 0, 5, 1);
  os_s32 p2 = proc_create(&t_pt, "t2", 0, 0, 5, 1);
  os_s32 p3 = proc_create(&t_pt, "t3", 0, 0, 5, 1);
  proc_admit(&t_pt, p1);
  proc_admit(&t_pt, p2);
  proc_admit(&t_pt, p3);

  /* Mutex */
  mutex_init(&t_mtx, "m1");
  OS_CHECK(mutex_lock(&t_mtx, p1, &t_pt) == OS_OK, "Mod03: mutex lock succeeds");
  OS_CHECK(mutex_lock(&t_mtx, p1, &t_pt) == OS_ERR_DEADLOCK,
           "Mod03: self-relock returns OS_ERR_DEADLOCK");
  OS_CHECK(mutex_lock(&t_mtx, p2, &t_pt) == OS_ERR_WOULDBLOCK,
           "Mod03: contending thread blocks");
  OS_CHECK(proc_find(&t_pt, p2)->state == PROC_BLOCKED, "Mod03: waiter PCB marked BLOCKED");
  OS_CHECK(mutex_unlock(&t_mtx, p2, &t_pt, 0) == OS_ERR_PERM,
           "Mod03: non-owner unlock rejected");
  os_s32 woken = 0;
  OS_CHECK(mutex_unlock(&t_mtx, p1, &t_pt, &woken) == OS_OK && woken == p2,
           "Mod03: unlock hands ownership to FIFO waiter");
  OS_CHECK(t_mtx.owner_pid == p2 && proc_find(&t_pt, p2)->state == PROC_READY,
           "Mod03: woken waiter is READY and owns mutex");
  mutex_unlock(&t_mtx, p2, &t_pt, 0);

  /* Semaphore */
  sem_init(&t_sem, "s1", 1, 2);
  OS_CHECK(sem_wait(&t_sem, p1, &t_pt) == OS_OK, "Mod03: sem_wait decrements 1->0");
  OS_CHECK(sem_wait(&t_sem, p2, &t_pt) == OS_ERR_WOULDBLOCK,
           "Mod03: sem_wait at 0 blocks waiter");
  OS_CHECK(sem_signal(&t_sem, &t_pt, &woken) == OS_OK && woken == p2,
           "Mod03: sem_signal wakes waiter");

  /* Condition variable broadcast */
  cond_init(&t_cv, "cv1");
  mutex_lock(&t_mtx, p1, &t_pt);
  OS_CHECK(cond_wait(&t_cv, &t_mtx, p1, &t_pt) == OS_ERR_WOULDBLOCK && !t_mtx.locked,
           "Mod03: cond_wait atomically unlocks mutex and blocks");
  mutex_lock(&t_mtx, p3, &t_pt);
  cond_wait(&t_cv, &t_mtx, p3, &t_pt);
  OS_CHECK(cond_broadcast(&t_cv, &t_pt) == 2, "Mod03: cond_broadcast wakes all 2 waiters");

  /* Reader-Writer Lock with writer preference */
  rwlock_init(&t_rw, "rw1", 1);
  OS_CHECK(rwlock_rdlock(&t_rw, p1, 0) == OS_OK, "Mod03: reader 1 acquires rwlock");
  OS_CHECK(rwlock_wrlock(&t_rw, p2, 0) == OS_ERR_WOULDBLOCK,
           "Mod03: writer blocks while reader active");
  OS_CHECK(rwlock_rdlock(&t_rw, p3, 0) == OS_ERR_WOULDBLOCK,
           "Mod03: writer-prefer blocks late reader to avoid writer starvation");
  OS_CHECK(rwlock_rdunlock(&t_rw, 0, &woken) == OS_OK && woken == p2,
           "Mod03: last reader wakes waiting writer");
  os_u32 r_woken = 0;
  OS_CHECK(rwlock_wrunlock(&t_rw, p2, 0, &r_woken) == OS_OK && r_woken == 1,
           "Mod03: writer unlock wakes waiting reader");

  /* Bounded Producer-Consumer */
  OS_CHECK(bbuf_init(&t_bb, 2) == OS_OK, "Mod03: bounded buffer init cap=2");
  OS_CHECK(bbuf_produce(&t_bb, p1, 111, 0) == OS_OK, "Mod03: produce #1");
  OS_CHECK(bbuf_produce(&t_bb, p1, 222, 0) == OS_OK, "Mod03: produce #2");
  OS_CHECK(bbuf_produce(&t_bb, p1, 333, 0) == OS_ERR_WOULDBLOCK,
           "Mod03: produce on full buffer blocks");
  os_u32 v1 = 0, v2 = 0;
  OS_CHECK(bbuf_consume(&t_bb, p2, &v1, 0) == OS_OK && v1 == 111,
           "Mod03: FIFO consume #1 == 111");
  OS_CHECK(bbuf_consume(&t_bb, p2, &v2, 0) == OS_OK && v2 == 222,
           "Mod03: FIFO consume #2 == 222");

  OS_PRINTF("[Module 03 - Synchronization]     %s\n",
            (g_os_failed == before) ? "PASS" : "FAIL");
}

/* ================= Module 04: Deadlock ================= */
static void
test_mod04_deadlock(void)
{
  int before = g_os_failed;
  const os_u32 total[3] = { 10, 5, 7 };
  OS_CHECK(banker_init(&t_bk, 5, 3, total) == OS_OK, "Mod04: banker init");

  const os_u32 m0[3] = { 7, 5, 3 }, a0[3] = { 0, 1, 0 };
  const os_u32 m1[3] = { 3, 2, 2 }, a1[3] = { 2, 0, 0 };
  const os_u32 m2[3] = { 9, 0, 2 }, a2[3] = { 3, 0, 2 };
  const os_u32 m3[3] = { 2, 2, 2 }, a3[3] = { 2, 1, 1 };
  const os_u32 m4[3] = { 4, 3, 3 }, a4[3] = { 0, 0, 2 };
  banker_set_process(&t_bk, 0, m0, a0);
  banker_set_process(&t_bk, 1, m1, a1);
  banker_set_process(&t_bk, 2, m2, a2);
  banker_set_process(&t_bk, 3, m3, a3);
  banker_set_process(&t_bk, 4, m4, a4);

  os_u32 seq[OS_BANKER_MAX_PROCS];
  os_u32 slen = 0;
  OS_CHECK(banker_is_safe(&t_bk, seq, &slen) == 1 && slen == 5,
           "Mod04: initial Silberschatz state is SAFE");

  const os_u32 r_safe[3]   = { 1, 0, 2 };
  const os_u32 r_wait[3]   = { 3, 3, 0 };
  const os_u32 r_unsafe[3] = { 0, 2, 0 };
  OS_CHECK(banker_request(&t_bk, 1, r_safe) == OS_OK,
           "Mod04: P1 safe request (1,0,2) granted");
  OS_CHECK(banker_request(&t_bk, 0, r_wait) == OS_ERR_WOULDBLOCK,
           "Mod04: P0 request (3,3,0) > avail (2,3,0) returns WOULDBLOCK");
  OS_CHECK(banker_request(&t_bk, 0, r_unsafe) == OS_ERR_DEADLOCK,
           "Mod04: P0 unsafe request (0,2,0) denied & rolled back");
  OS_CHECK(t_bk.available[0] == 2 && t_bk.available[1] == 3 && t_bk.available[2] == 0,
           "Mod04: available vector intact after rollback");
  OS_CHECK(banker_release(&t_bk, 1, r_safe) == OS_OK && t_bk.available[0] == 3,
           "Mod04: release restores resources");

  /* Wait-For Graph */
  wfg_init(&t_wfg, 4);
  wfg_add_edge(&t_wfg, 0, 1);
  wfg_add_edge(&t_wfg, 1, 2);
  OS_CHECK(wfg_detect_cycle(&t_wfg, 0, 0) == 0, "Mod04: acyclic WFG reports no deadlock");
  wfg_add_edge(&t_wfg, 2, 0);
  os_u32 cyc[OS_WFG_MAX_NODES];
  os_u32 clen = 0;
  OS_CHECK(wfg_detect_cycle(&t_wfg, cyc, &clen) == 1 && clen == 3,
           "Mod04: 3-node deadlock cycle detected");
  const os_u32 prios[4] = { 1, 2, 7, 3 };
  OS_CHECK(wfg_recover_victim(&t_wfg, prios) == 2,
           "Mod04: victim selector picks lowest-priority node (2)");
  OS_CHECK(wfg_detect_cycle(&t_wfg, 0, 0) == 0,
           "Mod04: WFG deadlock resolved after recovery");

  OS_PRINTF("[Module 04 - Deadlock Control]    %s\n",
            (g_os_failed == before) ? "PASS" : "FAIL");
}

/* ================= Module 05: Memory Allocator ================= */
static void
test_mod05_memalloc(void)
{
  int before = g_os_failed;
  os_u32 a = 0, b = 0, c = 0, d = 0;

  /* Best-Fit vs First-Fit hole placement */
  mem_contig_init(&t_ca, 1000, MEM_BEST_FIT);
  mem_contig_alloc(&t_ca, 1, 300, &a); /* [0..300) */
  mem_contig_alloc(&t_ca, 2, 100, &b); /* [300..400) */
  mem_contig_alloc(&t_ca, 3, 200, &c); /* [400..600) */
  mem_contig_free(&t_ca, a);           /* Hole 300B at 0 */
  mem_contig_free(&t_ca, c);           /* Coalesces with tail -> 600B at 400 */
  OS_CHECK(t_ca.coalesces == 1, "Mod05: adjacent free block coalesced");
  OS_CHECK(mem_contig_alloc(&t_ca, 4, 250, &d) == OS_OK && d == 0,
           "Mod05: Best-Fit chooses tighter 300B hole at addr 0");

  /* Compaction removes external fragmentation */
  MemStats ms_before, ms_after;
  mem_contig_stats(&t_ca, &ms_before);
  OS_CHECK(ms_before.ext_frag_x100 > 0, "Mod05: non-zero external frag before compact");
  mem_contig_compact(&t_ca);
  mem_contig_stats(&t_ca, &ms_after);
  OS_CHECK(ms_after.ext_frag_x100 == 0 && ms_after.free_block_count == 1,
           "Mod05: compaction yields 0% external fragmentation");

  /* Binary Buddy Allocator */
  OS_CHECK(buddy_init(&t_ba, 256, 8) == OS_OK, "Mod05: buddy init 64KB");
  os_u32 p1 = 0, p2 = 0;
  OS_CHECK(buddy_alloc(&t_ba, 300, &p1) == OS_OK, "Mod05: buddy alloc 300B -> 512B");
  OS_CHECK(buddy_alloc(&t_ba, 512, &p2) == OS_OK, "Mod05: buddy alloc 512B -> 512B");
  OS_CHECK(p2 == p1 + 512u, "Mod05: sibling buddy allocated at p1+512");
  OS_CHECK(buddy_internal_frag_bytes(&t_ba) == 212u,
           "Mod05: internal fragmentation = 512 - 300 = 212B");
  OS_CHECK(buddy_free(&t_ba, p1) == OS_OK && buddy_free(&t_ba, p2) == OS_OK,
           "Mod05: buddy free succeeds");
  OS_CHECK(buddy_free_blocks_at_order(&t_ba, 8) == 1 && t_ba.merges == t_ba.splits,
           "Mod05: recursive XOR merges fully restore root order-8 block");

  OS_PRINTF("[Module 05 - Memory Allocator]    %s\n",
            (g_os_failed == before) ? "PASS" : "FAIL");
}

/* ================= Module 06: Virtual Memory & TLB ================= */
static void
test_mod06_vmem(void)
{
  int before = g_os_failed;

  /* Protection & TLB check */
  vmem_init(&t_vm, 16, 4, 4, PAGE_REPL_LRU);
  vmem_map_page(&t_vm, 2, VM_PROT_R);
  os_u32 paddr = 0;
  OS_CHECK(vmem_translate(&t_vm, (2u << 12) | 0x123u, 0, &paddr) == OS_OK &&
           (paddr & 0xFFFu) == 0x123u,
           "Mod06: read translation preserves 12-bit page offset");
  OS_CHECK(vmem_translate(&t_vm, (2u << 12) | 0x456u, 0, &paddr) == OS_OK &&
           t_vm.tlb_hits == 1,
           "Mod06: second access to same VPN hits TLB");
  OS_CHECK(vmem_translate(&t_vm, (2u << 12), 1, &paddr) == OS_ERR_PERM &&
           t_vm.prot_faults == 1,
           "Mod06: write to read-only page triggers protection fault");

  /* Belady's Anomaly on classic reference string */
  const os_u32 belady[12] = { 1, 2, 3, 4, 1, 2, 5, 1, 2, 3, 4, 5 };
  vmem_init(&t_vm, 16, 3, 4, PAGE_REPL_FIFO);
  vmem_run_trace(&t_vm, belady, 0, 12);
  os_u32 fifo3 = t_vm.page_faults;

  vmem_init(&t_vm, 16, 4, 4, PAGE_REPL_FIFO);
  vmem_run_trace(&t_vm, belady, 0, 12);
  os_u32 fifo4 = t_vm.page_faults;
  OS_CHECK(fifo3 == 9 && fifo4 == 10,
           "Mod06: Belady's Anomaly verified (FIFO 3f=9 < 4f=10)");

  /* Optimal <= LRU <= FIFO on 3 frames */
  vmem_init(&t_vm, 16, 3, 4, PAGE_REPL_OPTIMAL);
  vmem_run_trace(&t_vm, belady, 0, 12);
  os_u32 opt3 = t_vm.page_faults;

  vmem_init(&t_vm, 16, 3, 4, PAGE_REPL_CLOCK);
  vmem_run_trace(&t_vm, belady, 0, 12);
  os_u32 clk3 = t_vm.page_faults;

  OS_CHECK(opt3 == 7 && clk3 <= 10,
           "Mod06: Optimal achieves minimum 7 faults; Clock operational");

  /* Dirty writeback tracking */
  const os_u32 wref[5] = { 0, 1, 2, 3, 4 };
  const os_u8  wflg[5] = { 1, 1, 0, 0, 0 };
  vmem_init(&t_vm, 16, 3, 4, PAGE_REPL_FIFO);
  vmem_run_trace(&t_vm, wref, wflg, 5);
  OS_CHECK(t_vm.dirty_writebacks == 2, "Mod06: 2 dirty evictions trigger 2 writebacks");

  OS_PRINTF("[Module 06 - Virtual Memory]      %s\n",
            (g_os_failed == before) ? "PASS" : "FAIL");
}

/* ================= Module 07: File System & Inodes ================= */
static void
test_mod07_filesystem(void)
{
  int before = g_os_failed;
  fs_format(&t_fs);
  os_u32 init_free_blks = t_fs.sb.free_blocks;
  os_u32 init_free_inos = t_fs.sb.free_inodes;

  OS_CHECK(fs_mkdir(&t_fs, "/usr") == OS_OK, "Mod07: mkdir /usr");
  OS_CHECK(fs_mkdir(&t_fs, "/usr/bin") == OS_OK, "Mod07: mkdir /usr/bin");

  /* Write > 6 direct blocks (6*64 = 384B) to test single-indirect block */
  os_s32 fd = fs_open(&t_fs, "/usr/bin/data", FS_O_RDWR | FS_O_CREATE);
  OS_CHECK(fd >= 0, "Mod07: create file /usr/bin/data");

  char wbuf[500];
  char rbuf[500];
  for (os_u32 i = 0; i < 500; i++) {
    wbuf[i] = (char)((i * 7u + 3u) & 0x7Fu);
  }
  OS_CHECK(fs_write(&t_fs, fd, wbuf, 500) == 500,
           "Mod07: write 500B spans direct + indirect blocks");
  OS_CHECK(fs_seek(&t_fs, fd, 0) == OS_OK, "Mod07: seek back to 0");
  os_zero(rbuf, sizeof(rbuf));
  OS_CHECK(fs_read(&t_fs, fd, rbuf, 500) == 500, "Mod07: read 500B back");

  os_u8 match = 1;
  for (os_u32 i = 0; i < 500; i++) {
    if (wbuf[i] != rbuf[i]) {
      match = 0;
      break;
    }
  }
  OS_CHECK(match == 1, "Mod07: byte-for-byte direct+indirect readback matches");

  /* Hard link & unlink reclamation */
  OS_CHECK(fs_link(&t_fs, "/usr/bin/data", "/usr/alias") == OS_OK,
           "Mod07: hard link created");
  FsStat st;
  OS_CHECK(fs_stat(&t_fs, "/usr/alias", &st) == OS_OK && st.nlink == 2 && st.size == 500,
           "Mod07: stat reports nlink=2, size=500");
  OS_CHECK(fs_unlink(&t_fs, "/usr/bin/data") == OS_OK,
           "Mod07: unlink original path keeps inode alive");
  OS_CHECK(fs_stat(&t_fs, "/usr/alias", &st) == OS_OK && st.nlink == 1,
           "Mod07: alias still accessible with nlink=1");
  OS_CHECK(fs_unlink(&t_fs, "/usr/alias") == OS_OK,
           "Mod07: unlink final link deferred while FD open");
  OS_CHECK(fs_close(&t_fs, fd) == OS_OK, "Mod07: closing last FD reclaims inode & blocks");
  OS_CHECK(t_fs.sb.free_blocks == init_free_blks,
           "Mod07: all direct+indirect blocks reclaimed");
  OS_CHECK(t_fs.sb.free_inodes == init_free_inos - 2u,
           "Mod07: file inode reclaimed (only 2 subdirs remain)");

  OS_PRINTF("[Module 07 - File System]         %s\n",
            (g_os_failed == before) ? "PASS" : "FAIL");
}

/* ================= Module 08: Disk I/O Scheduler ================= */
static void
test_mod08_disk_sched(void)
{
  int before = g_os_failed;
  const os_u32 reqs[8] = { 98, 183, 37, 122, 14, 124, 65, 67 };

  OS_CHECK(disk_schedule(DISK_FCFS, 200, 53, 1, reqs, 8, &t_disk) == OS_OK &&
           t_disk.total_seek == 640,
           "Mod08: FCFS total seek == 640");
  OS_CHECK(disk_schedule(DISK_SSTF, 200, 53, 1, reqs, 8, &t_disk) == OS_OK &&
           t_disk.total_seek == 236,
           "Mod08: SSTF total seek == 236");
  OS_CHECK(disk_schedule(DISK_SCAN, 200, 53, 1, reqs, 8, &t_disk) == OS_OK &&
           t_disk.total_seek == 331,
           "Mod08: SCAN (+1) total seek == 331");
  OS_CHECK(disk_schedule(DISK_CSCAN, 200, 53, 1, reqs, 8, &t_disk) == OS_OK &&
           t_disk.total_seek == 382,
           "Mod08: C-SCAN (+1) total seek == 382");
  OS_CHECK(disk_schedule(DISK_LOOK, 200, 53, 1, reqs, 8, &t_disk) == OS_OK &&
           t_disk.total_seek == 299,
           "Mod08: LOOK (+1) total seek == 299");
  OS_CHECK(disk_schedule(DISK_CLOOK, 200, 53, 1, reqs, 8, &t_disk) == OS_OK &&
           t_disk.total_seek == 322,
           "Mod08: C-LOOK (+1) total seek == 322");

  OS_PRINTF("[Module 08 - Disk I/O Scheduler]  %s\n",
            (g_os_failed == before) ? "PASS" : "FAIL");
}

/* ================= Module 09: IPC Subsystem ================= */
static void
test_mod09_ipc(void)
{
  int before = g_os_failed;
  ipc_init(&t_ipc);

  /* Pipe write, read, EOF, broken pipe */
  os_s32 p = ipc_pipe_create(&t_ipc);
  OS_CHECK(p >= 0, "Mod09: pipe created");
  OS_CHECK(ipc_pipe_write(&t_ipc, p, "HELLO-XV6", 9) == 9, "Mod09: pipe write 9B");
  char buf[16];
  os_zero(buf, sizeof(buf));
  OS_CHECK(ipc_pipe_read(&t_ipc, p, buf, 9) == 9 && os_strcmp(buf, "HELLO-XV6") == 0,
           "Mod09: pipe read matches written bytes");
  ipc_pipe_close_write(&t_ipc, p);
  OS_CHECK(ipc_pipe_read(&t_ipc, p, buf, 4) == 0, "Mod09: pipe returns EOF (0) when writer closed");
  ipc_pipe_close_read(&t_ipc, p);

  os_s32 p2 = ipc_pipe_create(&t_ipc);
  ipc_pipe_close_read(&t_ipc, p2);
  OS_CHECK(ipc_pipe_write(&t_ipc, p2, "X", 1) == OS_ERR_PERM,
           "Mod09: write to closed-read pipe returns EPIPE");
  ipc_pipe_close_write(&t_ipc, p2);

  /* Priority & typed Message Queue */
  os_s32 mq = ipc_mq_create(&t_ipc, 99, "cmdq");
  OS_CHECK(mq >= 0, "Mod09: message queue created");
  ipc_mq_send(&t_ipc, mq, 1, 10, 5, "low", 3);
  ipc_mq_send(&t_ipc, mq, 2, 20, 1, "high", 4);
  ipc_mq_send(&t_ipc, mq, 3, 30, 3, "typed", 5);
  OsIpcMsg m;
  OS_CHECK(ipc_mq_recv(&t_ipc, mq, 30, &m) == OS_OK && m.msg_type == 30 && m.len == 5,
           "Mod09: mq recv filters by msg_type=30");
  OS_CHECK(ipc_mq_recv(&t_ipc, mq, 0, &m) == OS_OK && m.priority == 1 && m.sender_pid == 2,
           "Mod09: mq recv(0) returns highest-priority message first");

  /* Shared Memory */
  os_s32 shm = ipc_shm_create(&t_ipc, 55, "ring", 64);
  OS_CHECK(shm >= 0, "Mod09: shared memory segment created");
  OS_CHECK(ipc_shm_attach(&t_ipc, shm, 10, 0) == OS_OK, "Mod09: PID 10 attach RW");
  OS_CHECK(ipc_shm_attach(&t_ipc, shm, 20, 1) == OS_OK, "Mod09: PID 20 attach RO");
  OS_CHECK(ipc_shm_write(&t_ipc, shm, 10, 4, "SHARED", 6) == 6,
           "Mod09: RW attacher writes at offset 4");
  OS_CHECK(ipc_shm_write(&t_ipc, shm, 20, 4, "FAIL", 4) == OS_ERR_PERM,
           "Mod09: RO attacher write rejected");
  os_zero(buf, sizeof(buf));
  OS_CHECK(ipc_shm_read(&t_ipc, shm, 20, 4, buf, 6) == 6 && os_strcmp(buf, "SHARED") == 0,
           "Mod09: RO attacher reads shared data");
  ipc_shm_unlink(&t_ipc, shm);
  ipc_shm_detach(&t_ipc, shm, 10);
  OS_CHECK(t_ipc.shms[shm].in_use == 1 && t_ipc.shms[shm].refcount == 1,
           "Mod09: unlinked SHM stays alive while refcount > 0");
  ipc_shm_detach(&t_ipc, shm, 20);
  OS_CHECK(t_ipc.shms[shm].in_use == 0,
           "Mod09: unlinked SHM auto-freed when refcount hits 0");

  OS_PRINTF("[Module 09 - IPC Subsystem]       %s\n",
            (g_os_failed == before) ? "PASS" : "FAIL");
}

/* ================= Module 10: Trap & Protection/ACL ================= */
static os_s32
custom_exc_handler(const OsTrapFrame *f, void *ctx)
{
  os_u32 *cnt = (os_u32 *)ctx;
  if (cnt) {
    (*cnt)++;
  }
  return (os_s32)f->arg0 + 1;
}

static void
test_mod10_trap_protect(void)
{
  int before = g_os_failed;
  trap_protect_init(&t_tp);

  os_u32 exc_hits = 0;
  OS_CHECK(trap_register(&t_tp, TRAP_VEC_DIV_ZERO, TRAP_KIND_EXCEPTION,
                         "div_zero", 0, custom_exc_handler, &exc_hits) == OS_OK,
           "Mod10: register custom exception handler");

  /* IRQ masking */
  OsTrapFrame tf;
  os_zero(&tf, sizeof(tf));
  tf.vector    = TRAP_VEC_TIMER_IRQ;
  tf.pid       = 3;
  tf.uid       = 1000;
  tf.from_priv = OS_PRIV_USER;
  trap_set_irq_enabled(&t_tp, 0);
  OS_CHECK(trap_dispatch(&t_tp, &tf, 0) == OS_ERR_WOULDBLOCK && t_tp.irqs_masked == 1,
           "Mod10: masked timer IRQ is deferred");
  trap_set_irq_enabled(&t_tp, 1);
  OS_CHECK(trap_dispatch(&t_tp, &tf, 0) == OS_OK && t_tp.irqs_handled == 1,
           "Mod10: unmasked timer IRQ dispatched");

  /* Privileged syscall enforcement */
  tf.vector = TRAP_VEC_SYSCALL_REBOOT;
  OS_CHECK(trap_dispatch(&t_tp, &tf, 0) == OS_ERR_PERM,
           "Mod10: user uid=1000 blocked from kernel-only reboot syscall");
  tf.uid = 0;
  OS_CHECK(trap_dispatch(&t_tp, &tf, 0) == OS_OK,
           "Mod10: root uid=0 allowed privileged reboot syscall");

  /* Custom exception dispatch */
  tf.vector = TRAP_VEC_DIV_ZERO;
  tf.arg0   = 41;
  os_s32 rv = 0;
  OS_CHECK(trap_dispatch(&t_tp, &tf, &rv) == OS_OK && rv == 42 && exc_hits == 1,
           "Mod10: exception vector invoked with return value 42");

  /* ACL with explicit deny beating allow */
  os_s32 obj = sec_create_object(&t_tp, "/etc/secret", 100, SEC_PERM_RW, 0);
  OS_CHECK(obj >= 0, "Mod10: security object created");
  OS_CHECK(sec_check_access(&t_tp, obj, 5, 200, OS_PRIV_USER, SEC_PERM_READ) == OS_ERR_PERM,
           "Mod10: non-owner denied by default");
  sec_acl_grant(&t_tp, obj, 200, SEC_PERM_READ);
  OS_CHECK(sec_check_access(&t_tp, obj, 5, 200, OS_PRIV_USER, SEC_PERM_READ) == OS_OK,
           "Mod10: ACL grant allows READ for uid=200");
  sec_acl_deny(&t_tp, obj, 100, SEC_PERM_WRITE);
  OS_CHECK(sec_check_access(&t_tp, obj, 5, 100, OS_PRIV_USER, SEC_PERM_WRITE) == OS_ERR_PERM,
           "Mod10: explicit DENY overrides owner WRITE permission");
  OS_CHECK(sec_check_access(&t_tp, obj, 1, 0, OS_PRIV_KERNEL, SEC_PERM_ALL) == OS_OK,
           "Mod10: kernel mode bypasses discretionary ACL");
  OS_CHECK(t_tp.audit_count > 0, "Mod10: audit log recorded trap & ACL events");

  OS_PRINTF("[Module 10 - Trap & Security]     %s\n",
            (g_os_failed == before) ? "PASS" : "FAIL");
}

/* ================= Full 10-Module Integration Test ================= */
static void
test_integrated_os(void)
{
  int before = g_os_failed;
  OsIntegratedReport rep;
  OS_CHECK(os_system_run_integrated(&t_sys, &rep) == OS_OK,
           "Integ: os_system_run_integrated succeeds");
  OS_CHECK(rep.procs_completed == 4, "Integ: all 4 processes completed");
  OS_CHECK(rep.bbuf_items_transferred == 4, "Integ: 4 items transferred via bounded buf");
  OS_CHECK(rep.banker_safe_grants == 1 && rep.banker_unsafe_denials == 1,
           "Integ: Banker granted 1 safe and denied 1 unsafe request");
  OS_CHECK(rep.wfg_deadlocks_recovered == 1, "Integ: WFG detected and recovered 1 deadlock");
  OS_CHECK(rep.buddy_merges > 0, "Integ: buddy allocator merged freed blocks");
  OS_CHECK(rep.vm_page_faults > 0 && rep.vm_tlb_hit_rate_x100 > 0,
           "Integ: VMem paging and TLB hits active");
  OS_CHECK(rep.fs_bytes_verified == 18, "Integ: FS boot log verified (18B)");
  OS_CHECK(rep.disk_sstf_seek == 236, "Integ: Disk SSTF seek == 236");
  OS_CHECK(rep.ipc_bytes_and_msgs == 17, "Integ: IPC Pipe(7)+MQ(6)+SHM(4) == 17B");
  OS_CHECK(rep.traps_handled > 0 && rep.acl_denials_enforced == 2,
           "Integ: Trap dispatcher + 2 security denials enforced");

  OS_PRINTF("[Integration - 10-Module OS Sim]  %s\n",
            (g_os_failed == before) ? "PASS" : "FAIL");
}

int
os_run_all_tests(void)
{
  g_os_passed = 0;
  g_os_failed = 0;

  OS_PRINTF("============================================================\n");
  OS_PRINTF("  xv6-ris 10-Module Operating System Automated Testbench\n");
  OS_PRINTF("============================================================\n");

  test_mod01_process();
  test_mod02_scheduler();
  test_mod03_sync();
  test_mod04_deadlock();
  test_mod05_memalloc();
  test_mod06_vmem();
  test_mod07_filesystem();
  test_mod08_disk_sched();
  test_mod09_ipc();
  test_mod10_trap_protect();
  test_integrated_os();

  OS_PRINTF("------------------------------------------------------------\n");
  OS_PRINTF("  Total Checks: %d  |  Passed: %d  |  Failed: %d\n",
            g_os_passed + g_os_failed, g_os_passed, g_os_failed);
  OS_PRINTF("============================================================\n");

  return g_os_failed;
}
