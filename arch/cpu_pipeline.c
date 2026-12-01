#include "arch/cpu_pipeline.h"
#include "arch/riscv_asm.h"

CpuConfig
cpu_default_config(void)
{
  CpuConfig cfg;
  cfg.bp_mode            = BP_TWO_BIT_BIMODAL;
  cfg.cache_sets         = 16;
  cfg.cache_ways         = 2;
  cfg.cache_block_size   = 16;
  cfg.cache_policy       = CACHE_WRITE_BACK;
  cfg.cache_hit_latency  = 1;
  cfg.cache_miss_penalty = 4;
  return cfg;
}

int
cpu_init(RiscvPipelineCPU *cpu, const CpuConfig *cfg)
{
  if (!cpu) return -1;
  CpuConfig def = cpu_default_config();
  const CpuConfig *c = cfg ? cfg : &def;

  arch_zero(cpu, sizeof(*cpu));

  if_init(&cpu->if_unit);
  id_init(&cpu->id_unit);
  regfile_init(&cpu->regfile);
  ex_init(&cpu->ex_unit);
  mem_init(&cpu->mem_unit);
  wb_init(&cpu->wb_unit);
  hazard_init(&cpu->hazard);
  forwarding_init(&cpu->forwarding);
  bp_init(&cpu->bpred, c->bp_mode);
  if (cache_init(&cpu->cache,
                 c->cache_sets,
                 c->cache_ways,
                 c->cache_block_size,
                 c->cache_policy,
                 c->cache_hit_latency,
                 c->cache_miss_penalty) != 0) {
    return -1;
  }

  cpu->if_id.instr  = ARCH_NOP_INSTR;
  cpu->id_ex.instr  = ARCH_NOP_INSTR;
  cpu->ex_mem.instr = ARCH_NOP_INSTR;
  cpu->mem_wb.instr = ARCH_NOP_INSTR;
  return 0;
}

int
cpu_load_program(RiscvPipelineCPU *cpu, const arch_u32 *prog, arch_u32 words)
{
  if (!cpu || !prog) return -1;
  return if_load_program(&cpu->if_unit, prog, words);
}

/*
 * Advance the 5-stage pipelined processor by exactly 1 clock cycle.
 * Returns 1 if CPU is still running, 0 if halted.
 */
int
cpu_step(RiscvPipelineCPU *cpu)
{
  if (!cpu || cpu->halted) {
    return 0;
  }

  /* Snapshot current inter-stage registers for combinational evaluation */
  IF_ID_Reg  cur_if_id  = cpu->if_id;
  ID_EX_Reg  cur_id_ex  = cpu->id_ex;
  EX_MEM_Reg cur_ex_mem = cpu->ex_mem;
  MEM_WB_Reg cur_mem_wb = cpu->mem_wb;

  /* Pre-compute forwarding source values from current EX/MEM and MEM/WB */
  arch_u32 ex_mem_val = cur_ex_mem.alu_result;
  arch_u32 mem_wb_val = wb_select_value(&cur_mem_wb);
  arch_u8  wb_we      = (cur_mem_wb.valid && cur_mem_wb.ctrl.reg_write && cur_mem_wb.rd != 0) ? 1 : 0;
  arch_u8  wb_rd      = cur_mem_wb.rd;

  /* 1. Module 8: Resolve data forwarding for instruction currently in EX */
  forwarding_resolve(&cpu->forwarding, &cur_id_ex, &cur_ex_mem, &cur_mem_wb);

  /* 2. Module 6: Write-Back (first half of cycle: updates RegFile) */
  wb_step(&cpu->wb_unit, &cpu->regfile, &cur_mem_wb);
  if (cpu->wb_unit.halted) {
    cpu->cycles++;
    cpu->halted = 1;
    cache_flush_all(&cpu->cache);
    return 0;
  }

  /* 3. Module 5 + Module 10: Memory Access & L1 Cache */
  MEM_WB_Reg next_mem_wb;
  arch_u8 mem_cache_stall = mem_step(&cpu->mem_unit, &cpu->cache, &cur_ex_mem, &next_mem_wb);

  /* 4. Module 4 + Module 9: Execute & Branch/Jump Resolution */
  EX_MEM_Reg next_ex_mem = cur_ex_mem;
  arch_u8 ex_mispredicted = 0;
  arch_u32 redirect_pc = 0;

  if (!mem_cache_stall) {
    ex_step(&cpu->ex_unit,
            &cpu->bpred,
            &cur_id_ex,
            cpu->forwarding.fwd_a,
            cpu->forwarding.fwd_b,
            ex_mem_val,
            mem_wb_val,
            &next_ex_mem,
            0);
    if (next_ex_mem.valid && next_ex_mem.mispredicted) {
      ex_mispredicted = 1;
      redirect_pc = next_ex_mem.branch_target;
    }
  }

  /* 5. Module 7: Hazard Detection (Cache stall / Control flush / Load-Use stall) */
  hazard_detect(&cpu->hazard, &cur_if_id, &cur_id_ex, ex_mispredicted, mem_cache_stall);

  /* 6. Module 2 + Module 3: Instruction Decode (second half of cycle) */
  ID_EX_Reg next_id_ex = cur_id_ex;
  id_step(&cpu->id_unit,
          &cpu->regfile,
          &cur_if_id,
          &next_id_ex,
          cpu->hazard.stall_all,
          cpu->hazard.flush_id_ex);

  /*
   * If ID/EX is frozen during a MEM cache miss stall while WB retires a
   * register write, capture the retiring WB value into the stalled ID/EX
   * operand latches so it is not lost after MEM/WB drains.
   */
  if (cpu->hazard.stall_all && next_id_ex.valid && wb_we) {
    if (next_id_ex.rs1 == wb_rd) {
      next_id_ex.rs1_val = mem_wb_val;
      cpu->regfile.wb_bypass_count++;
    }
    if (next_id_ex.rs2 == wb_rd) {
      next_id_ex.rs2_val = mem_wb_val;
      cpu->regfile.wb_bypass_count++;
    }
  }

  /* Track WB-to-ID internal bypass events when ID read the register WB just wrote */
  if (!cpu->hazard.stall_all && !cpu->hazard.flush_id_ex && next_id_ex.valid && wb_we) {
    if (next_id_ex.rs1 == wb_rd) cpu->regfile.wb_bypass_count++;
    if (next_id_ex.rs2 == wb_rd) cpu->regfile.wb_bypass_count++;
  }

  /* 7. Module 1 + Module 9: Instruction Fetch */
  IF_ID_Reg next_if_id = cur_if_id;
  if_step(&cpu->if_unit,
          &cpu->bpred,
          &next_if_id,
          cpu->hazard.stall_if,
          cpu->hazard.flush_if_id,
          ex_mispredicted && !mem_cache_stall,
          redirect_pc);

  /* Latch pipeline registers on rising clock edge */
  cpu->mem_wb = next_mem_wb;
  cpu->ex_mem = next_ex_mem;
  cpu->id_ex  = next_id_ex;
  cpu->if_id  = next_if_id;
  cpu->cycles++;

  /* Stop if pipeline has completely drained past end of program */
  if (!cpu->if_id.valid && !cpu->id_ex.valid && !cpu->ex_mem.valid &&
      !cpu->mem_wb.valid && (cpu->if_unit.pc >> 2) >= cpu->if_unit.prog_words) {
    cpu->halted = 1;
    cache_flush_all(&cpu->cache);
    return 0;
  }

  return 1;
}

arch_u32
cpu_run(RiscvPipelineCPU *cpu, arch_u32 max_cycles)
{
  arch_u32 ran = 0;
  while (ran < max_cycles && cpu_step(cpu)) {
    ran++;
  }
  return cpu->cycles;
}

/* Returns CPI * 100 (e.g. 125 means 1.25 cycles per instruction) */
arch_u32
cpu_cpi_x100(const RiscvPipelineCPU *cpu)
{
  if (!cpu || cpu->wb_unit.retired_count == 0) {
    return 0;
  }
  return (arch_u32)(((arch_u64)cpu->cycles * 100u) / cpu->wb_unit.retired_count);
}

/* ================= Built-In RV32I Benchmark Programs ================= */

int
cpu_load_demo(RiscvPipelineCPU *cpu, ArchDemoProgram demo)
{
  if (!cpu) return -1;

  if (demo == PROG_FIBONACCI) {
    /*
     * Computes Fibonacci(10) = 55 into x10 (a0) and stores it at DMEM[0].
     * x1 = 0 (a), x2 = 1 (b), x3 = 10 (N), x4 = 0 (i)
     */
    const arch_u32 prog[] = {
      RV_ADDI(1, 0, 0),       /* 0x00: x1 = 0 */
      RV_ADDI(2, 0, 1),       /* 0x04: x2 = 1 */
      RV_ADDI(3, 0, 10),      /* 0x08: x3 = 10 */
      RV_ADDI(4, 0, 0),       /* 0x0C: x4 = 0 */
      /* loop (0x10): */
      RV_BEQ(4, 3, 24),       /* 0x10: if x4 == x3 goto done (0x28) */
      RV_ADD(5, 1, 2),        /* 0x14: x5 = x1 + x2 */
      RV_ADDI(1, 2, 0),       /* 0x18: x1 = x2 */
      RV_ADDI(2, 5, 0),       /* 0x1C: x2 = x5 */
      RV_ADDI(4, 4, 1),       /* 0x20: x4 = x4 + 1 */
      RV_JAL(0, -20),         /* 0x24: jump back to loop (0x10) */
      /* done (0x28): */
      RV_ADDI(10, 1, 0),      /* 0x28: a0 (x10) = x1 = 55 */
      RV_SW(10, 0, 0),        /* 0x2C: DMEM[0] = 55 */
      RV_EBREAK()             /* 0x30: halt */
    };
    return cpu_load_program(cpu, prog, sizeof(prog) / sizeof(prog[0]));
  }

  if (demo == PROG_HAZARD_DEMO) {
    /*
     * Exercises:
     *  - EX-to-EX forwarding (x1 -> x2 -> x3)
     *  - MEM-to-EX forwarding
     *  - Load-Use Hazard stall (LW x5 immediately used by ADD x6, x5, x2)
     * Expected: x1=10, x2=25, x3=35, x5=35, x6=60, x10=60
     */
    const arch_u32 prog[] = {
      RV_ADDI(1, 0, 10),      /* 0x00: x1 = 10 */
      RV_ADDI(2, 1, 15),      /* 0x04: x2 = x1 + 15 = 25 (EX->EX fwd x1) */
      RV_ADD(3, 1, 2),        /* 0x08: x3 = x1 + x2 = 35 (MEM->EX x1, EX->EX x2) */
      RV_SW(3, 0, 64),        /* 0x0C: DMEM[64] = 35 (EX->EX fwd x3) */
      RV_LW(5, 0, 64),        /* 0x10: x5 = DMEM[64] = 35 */
      RV_ADD(6, 5, 2),        /* 0x14: x6 = x5 + x2 = 60 (LOAD-USE STALL + MEM->EX x5!) */
      RV_ADDI(10, 6, 0),      /* 0x18: a0 (x10) = 60 */
      RV_EBREAK()             /* 0x1C: halt */
    };
    return cpu_load_program(cpu, prog, sizeof(prog) / sizeof(prog[0]));
  }

  if (demo == PROG_BRANCH_LOOP) {
    /*
     * 20-iteration accumulation loop: sum(1..20) = 210 into x10 (a0).
     * Greatly showcases 2-bit bimodal branch predictor vs. static not-taken!
     */
    const arch_u32 prog[] = {
      RV_ADDI(1, 0, 1),       /* 0x00: i = 1 */
      RV_ADDI(2, 0, 21),      /* 0x04: limit = 21 */
      RV_ADDI(3, 0, 0),       /* 0x08: sum = 0 */
      /* loop (0x0C): */
      RV_ADD(3, 3, 1),        /* 0x0C: sum += i */
      RV_ADDI(1, 1, 1),       /* 0x10: i++ */
      RV_BLT(1, 2, -8),       /* 0x14: if i < 21 goto 0x0C (taken 19x, not-taken 1x) */
      RV_ADDI(10, 3, 0),      /* 0x18: a0 (x10) = 210 */
      RV_EBREAK()             /* 0x1C: halt */
    };
    return cpu_load_program(cpu, prog, sizeof(prog) / sizeof(prog[0]));
  }

  if (demo == PROG_CACHE_DEMO) {
    /*
     * Writes 16 sequential words (64 bytes = 4 cache blocks of 16 bytes),
     * then reads them back twice to demonstrate spatial + temporal locality
     * (L1 cache misses on cold fill, then high hit rate on reuse!).
     * Stores total sum = 2 * sum(1..16) = 272 in x10 (a0).
     */
    const arch_u32 prog[] = {
      RV_ADDI(1, 0, 0),       /* 0x00: offset = 0 */
      RV_ADDI(2, 0, 64),      /* 0x04: end = 64 bytes (16 words) */
      RV_ADDI(3, 0, 1),       /* 0x08: val = 1 */
      /* write_loop (0x0C): */
      RV_SW(3, 1, 0),         /* 0x0C: DMEM[offset] = val */
      RV_ADDI(3, 3, 1),       /* 0x10: val++ */
      RV_ADDI(1, 1, 4),       /* 0x14: offset += 4 */
      RV_BLT(1, 2, -12),      /* 0x18: if offset < 64 goto 0x0C */

      /* Two read passes over the cached array */
      RV_ADDI(10, 0, 0),      /* 0x1C: total_sum = 0 */
      RV_ADDI(6, 0, 2),       /* 0x20: passes = 2 */
      /* pass_loop (0x24): */
      RV_ADDI(1, 0, 0),       /* 0x24: offset = 0 */
      /* read_loop (0x28): */
      RV_LW(4, 1, 0),         /* 0x28: tmp = DMEM[offset] */
      RV_ADD(10, 10, 4),      /* 0x2C: total_sum += tmp */
      RV_ADDI(1, 1, 4),       /* 0x30: offset += 4 */
      RV_BLT(1, 2, -12),      /* 0x34: if offset < 64 goto 0x28 */
      RV_ADDI(6, 6, -1),      /* 0x38: passes-- */
      RV_BNE(6, 0, -24),      /* 0x3C: if passes != 0 goto 0x24 */
      RV_EBREAK()             /* 0x40: halt */
    };
    return cpu_load_program(cpu, prog, sizeof(prog) / sizeof(prog[0]));
  }

  return -1;
}
