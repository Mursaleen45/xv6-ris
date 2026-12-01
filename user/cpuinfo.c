#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/archinfo.h"
#include "user/user.h"

int
main(int argc, char *argv[])
{
  struct archinfo info;

  if (archinfo(&info) < 0) {
    printf("cpuinfo: archinfo syscall failed\n");
    exit(1);
  }

  uint64 free_kb = (info.free_pages * info.page_size) / 1024;
  uint64 total_mb = info.total_mem_bytes / (1024 * 1024);

  printf("============================================================\n");
  printf("  xv6-riscv Computer Architecture & 10-Module CPU Info\n");
  printf("============================================================\n");
  printf("  Host ISA          : RV64GC (Sv39 Virtual Memory)\n");
  printf("  Max Harts (NCPU)  : %d  (Current Hart ID: %d)\n", info.max_cpus, info.hartid);
  printf("  Timer Ticks       : %u\n", info.ticks);
  printf("  Active Processes  : %d\n", info.active_procs);
  printf("  Physical RAM      : %lu MB  (Page Size: %lu bytes)\n", total_mb, info.page_size);
  printf("  Free Pages        : %lu pages (%lu KB free)\n", info.free_pages, free_kb);
  printf("------------------------------------------------------------\n");
  printf("  Installed Pipelined RISC-V Modules: %d\n", info.arch_modules);
  printf("   01. IF Stage         - PC, IMEM, Next-PC Mux, IF/ID Latch\n");
  printf("   02. ID Stage         - RV32I Decoder, ImmGen, Control Unit\n");
  printf("   03. Register File    - 32x32-bit, x0=0, WB-to-ID Bypass\n");
  printf("   04. EX Stage & ALU   - 12 ALU Ops, Flags, 6 Branch Comps\n");
  printf("   05. MEM Stage        - LB/LH/LW/LBU/LHU & SB/SH/SW Unit\n");
  printf("   06. WB Stage         - WB Mux, Commit & InstRet Counter\n");
  printf("   07. Hazard Unit      - Load-Use Stall, Control/Cache Stall\n");
  printf("   08. Forwarding Unit  - EX-to-EX & MEM-to-EX Data Bypass\n");
  printf("   09. Branch Predictor - 2-Bit Bimodal PHT + 64-Entry BTB\n");
  printf("   10. L1 Data Cache    - N-Way Set-Assoc, LRU, Write-Back\n");
  printf("============================================================\n");
  printf("  Try: 'archsim all', 'archsim trace', or 'archtest'\n");

  exit(0);
}
