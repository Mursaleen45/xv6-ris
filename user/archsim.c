#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"
#include "arch/cpu_pipeline.h"

/* Static instances avoid overflowing xv6's 4KB user stack */
static RiscvPipelineCPU sim_cpu;
static RiscvPipelineCPU sim_cpu_cmp;

static void
print_pct_x100(arch_u32 val_x100)
{
  arch_u32 whole = val_x100 / 100u;
  arch_u32 frac  = val_x100 % 100u;
  if (frac < 10) {
    printf("%u.0%u", whole, frac);
  } else {
    printf("%u.%u", whole, frac);
  }
}

static void
print_cpu_report(const char *title, const RiscvPipelineCPU *cpu)
{
  printf("\n--- %s ---\n", title);
  printf("  Result a0 (x10) : %u   | Halted: %s\n",
         regfile_peek(&cpu->regfile, 10),
         cpu->halted ? "YES" : "NO");
  printf("  Cycles / InstRet: %u / %u  (CPI = ",
         cpu->cycles, cpu->wb_unit.retired_count);
  print_pct_x100(cpu_cpi_x100(cpu));
  printf(")\n");
  printf("  IF/ID/EX/MEM/WB : Fetched=%u Decoded=%u ALU=%u Loads=%u Stores=%u\n",
         cpu->if_unit.fetched_count,
         cpu->id_unit.decoded_count,
         cpu->ex_unit.alu_ops_count,
         cpu->mem_unit.load_count,
         cpu->mem_unit.store_count);
  printf("  RegFile (Mod 3) : Reads=%u Writes=%u WB-Bypass=%u\n",
         cpu->regfile.read_count,
         cpu->regfile.write_count,
         cpu->regfile.wb_bypass_count);
  printf("  Hazards (Mod 7) : LoadUseStalls=%u ControlFlushes=%u CacheStalls=%u\n",
         cpu->hazard.load_use_stalls,
         cpu->hazard.control_flushes,
         cpu->hazard.cache_stalls);
  printf("  Forward (Mod 8) : EX->EX=%u MEM->EX=%u\n",
         cpu->forwarding.ex_mem_forwards,
         cpu->forwarding.mem_wb_forwards);
  printf("  Branch  (Mod 9) : Pred=%u Correct=%u Mispred=%u Acc=",
         cpu->bpred.predictions,
         cpu->bpred.correct,
         cpu->bpred.mispredictions);
  print_pct_x100(bp_accuracy_x100(&cpu->bpred));
  printf("%%\n");
  printf("  L1Cache (Mod10) : Hits=%u Misses=%u Evict=%u WB=%u HitRate=",
         cpu->cache.hits,
         cpu->cache.misses,
         cpu->cache.evictions,
         cpu->cache.writebacks);
  print_pct_x100(cache_hit_rate_x100(&cpu->cache));
  printf("%%\n");
}

static void
run_demo_fib(void)
{
  CpuConfig cfg = cpu_default_config();
  cpu_init(&sim_cpu, &cfg);
  cpu_load_demo(&sim_cpu, PROG_FIBONACCI);
  cpu_run(&sim_cpu, 1000);
  print_cpu_report("Benchmark 1: Fibonacci(10) [Expected a0 = 55]", &sim_cpu);
}

static void
run_demo_hazard(void)
{
  CpuConfig cfg = cpu_default_config();
  cpu_init(&sim_cpu, &cfg);
  cpu_load_demo(&sim_cpu, PROG_HAZARD_DEMO);
  cpu_run(&sim_cpu, 500);
  print_cpu_report("Benchmark 2: Data Hazard & Forwarding [Expected a0 = 60]", &sim_cpu);
}

static void
run_demo_branch(void)
{
  CpuConfig cfg_static = cpu_default_config();
  cfg_static.bp_mode = BP_STATIC_NOT_TAKEN;
  cpu_init(&sim_cpu, &cfg_static);
  cpu_load_demo(&sim_cpu, PROG_BRANCH_LOOP);
  cpu_run(&sim_cpu, 1000);
  print_cpu_report("Benchmark 3A: Loop Sum(1..20) - Static Not-Taken BP", &sim_cpu);

  CpuConfig cfg_dyn = cpu_default_config();
  cfg_dyn.bp_mode = BP_TWO_BIT_BIMODAL;
  cpu_init(&sim_cpu_cmp, &cfg_dyn);
  cpu_load_demo(&sim_cpu_cmp, PROG_BRANCH_LOOP);
  cpu_run(&sim_cpu_cmp, 1000);
  print_cpu_report("Benchmark 3B: Loop Sum(1..20) - 2-Bit Dynamic Bimodal BP", &sim_cpu_cmp);

  printf("\n  >> Branch Predictor Speedup: %u cycles saved (%u -> %u cycles)\n",
         sim_cpu.cycles - sim_cpu_cmp.cycles, sim_cpu.cycles, sim_cpu_cmp.cycles);
}

static void
run_demo_cache(void)
{
  CpuConfig cfg = cpu_default_config();
  cpu_init(&sim_cpu, &cfg);
  cpu_load_demo(&sim_cpu, PROG_CACHE_DEMO);
  cpu_run(&sim_cpu, 2000);
  print_cpu_report("Benchmark 4: L1 Cache Locality [Expected a0 = 272]", &sim_cpu);
}

static void
run_pipeline_trace(void)
{
  CpuConfig cfg = cpu_default_config();
  cfg.cache_miss_penalty = 2; /* short miss penalty for compact trace */
  cpu_init(&sim_cpu, &cfg);
  cpu_load_demo(&sim_cpu, PROG_HAZARD_DEMO);

  printf("\n=== Cycle-by-Cycle 5-Stage Pipeline Trace (Hazard & Forwarding Demo) ===\n");
  printf("Cyc | IF/ID     | ID/EX     | EX/MEM    | MEM/WB    | Flags\n");
  printf("----+-----------+-----------+-----------+-----------+---------------------\n");

  while (!sim_cpu.halted && sim_cpu.cycles < 40) {
    cpu_step(&sim_cpu);
    const char *s_if  = sim_cpu.if_id.valid  ? id_instr_mnemonic(sim_cpu.if_id.instr)  : "---";
    const char *s_id  = sim_cpu.id_ex.valid  ? id_instr_mnemonic(sim_cpu.id_ex.instr)  : "---";
    const char *s_ex  = sim_cpu.ex_mem.valid ? id_instr_mnemonic(sim_cpu.ex_mem.instr) : "---";
    const char *s_mem = sim_cpu.mem_wb.valid ? id_instr_mnemonic(sim_cpu.mem_wb.instr) : "---";

    printf("%u\t| %s\t| %s\t| %s\t| %s\t|", sim_cpu.cycles, s_if, s_id, s_ex, s_mem);
    if (sim_cpu.hazard.stall_all) printf(" CACHE_STALL");
    else if (sim_cpu.hazard.stall_if) printf(" LOAD_USE_STALL");
    if (sim_cpu.forwarding.fwd_a == FWD_FROM_EX_MEM ||
        sim_cpu.forwarding.fwd_b == FWD_FROM_EX_MEM)
      printf(" FWD_EX");
    if (sim_cpu.forwarding.fwd_a == FWD_FROM_MEM_WB ||
        sim_cpu.forwarding.fwd_b == FWD_FROM_MEM_WB)
      printf(" FWD_MEM");
    printf("\n");
  }
  printf("Final a0 (x10) = %u\n", regfile_peek(&sim_cpu.regfile, 10));
}

int
main(int argc, char *argv[])
{
  if (argc < 2) {
    printf("Usage: archsim <fib | hazard | branch | cache | trace | all>\n");
    exit(0);
  }

  if (strcmp(argv[1], "fib") == 0) {
    run_demo_fib();
  } else if (strcmp(argv[1], "hazard") == 0) {
    run_demo_hazard();
  } else if (strcmp(argv[1], "branch") == 0) {
    run_demo_branch();
  } else if (strcmp(argv[1], "cache") == 0) {
    run_demo_cache();
  } else if (strcmp(argv[1], "trace") == 0) {
    run_pipeline_trace();
  } else if (strcmp(argv[1], "all") == 0) {
    run_demo_fib();
    run_demo_hazard();
    run_demo_branch();
    run_demo_cache();
  } else {
    printf("archsim: unknown mode '%s'\n", argv[1]);
    printf("Usage: archsim <fib | hazard | branch | cache | trace | all>\n");
    exit(1);
  }

  exit(0);
}
