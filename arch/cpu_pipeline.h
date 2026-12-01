#ifndef ARCH_CPU_PIPELINE_H
#define ARCH_CPU_PIPELINE_H

#include "arch/arch_types.h"
#include "arch/mod01_if_stage.h"
#include "arch/mod02_id_stage.h"
#include "arch/mod03_regfile.h"
#include "arch/mod04_ex_stage.h"
#include "arch/mod05_mem_stage.h"
#include "arch/mod06_wb_stage.h"
#include "arch/mod07_hazard_unit.h"
#include "arch/mod08_forwarding_unit.h"
#include "arch/mod09_branch_predictor.h"
#include "arch/mod10_cache.h"

/* Built-in demo / benchmark program identifiers */
typedef enum {
  PROG_FIBONACCI   = 0, /* Computes Fib(10) = 55 in x10 (a0) */
  PROG_HAZARD_DEMO = 1, /* Triggers EX-EX, MEM-EX forwarding + Load-Use stall */
  PROG_BRANCH_LOOP = 2, /* 20-iteration loop stressing Branch Predictor + BTB */
  PROG_CACHE_DEMO  = 3  /* Sequential & strided array accesses stressing L1 Cache */
} ArchDemoProgram;

/* Configuration options for initializing the 10-module CPU */
typedef struct {
  BranchPredMode   bp_mode;
  arch_u32         cache_sets;
  arch_u32         cache_ways;
  arch_u32         cache_block_size;
  CacheWritePolicy cache_policy;
  arch_u32         cache_hit_latency;
  arch_u32         cache_miss_penalty;
} CpuConfig;

CpuConfig cpu_default_config(void);
int       cpu_init(RiscvPipelineCPU *cpu, const CpuConfig *cfg);
int       cpu_load_program(RiscvPipelineCPU *cpu, const arch_u32 *prog, arch_u32 words);
int       cpu_load_demo(RiscvPipelineCPU *cpu, ArchDemoProgram demo);
int       cpu_step(RiscvPipelineCPU *cpu);
arch_u32  cpu_run(RiscvPipelineCPU *cpu, arch_u32 max_cycles);
arch_u32  cpu_cpi_x100(const RiscvPipelineCPU *cpu);

#endif /* ARCH_CPU_PIPELINE_H */
