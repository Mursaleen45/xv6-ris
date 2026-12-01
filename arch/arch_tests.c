#ifdef ARCH_HOST_TEST
#include <stdio.h>
#define ARCH_PRINTF printf
#else
#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"
#define ARCH_PRINTF printf
#endif

#include "arch/arch_tests.h"
#include "arch/cpu_pipeline.h"
#include "arch/riscv_asm.h"

static int g_checks_passed = 0;
static int g_checks_failed = 0;

#define CHECK(cond, msg)                                                       \
  do {                                                                         \
    if (cond) {                                                                \
      g_checks_passed++;                                                       \
    } else {                                                                   \
      g_checks_failed++;                                                       \
      ARCH_PRINTF("  [FAIL] %s\n", msg);                                       \
    }                                                                          \
  } while (0)

/* Static instances avoid overflowing xv6's 4KB user stack */
static RiscvPipelineCPU g_cpu;
static RiscvPipelineCPU g_cpu2;
static IFStage          g_if;
static BranchPredictor  g_bp;
static L1Cache          g_cache;

/* ================= Module 1: IF Stage Testbench ================= */
static void
test_mod01_if_stage(void)
{
  int before = g_checks_failed;
  IF_ID_Reg if_id;
  arch_zero(&if_id, sizeof(if_id));
  bp_init(&g_bp, BP_STATIC_NOT_TAKEN);

  const arch_u32 prog[] = {
    RV_ADDI(1, 0, 5),
    RV_ADDI(2, 0, 10),
    RV_ADD(3, 1, 2),
    RV_EBREAK()
  };

  CHECK(if_load_program(&g_if, prog, 4) == 0, "IF: load program succeeds");
  CHECK(g_if.pc == 0, "IF: initial PC == 0");

  /* Sequential fetch 0 -> 4 */
  if_step(&g_if, &g_bp, &if_id, 0, 0, 0, 0);
  CHECK(if_id.valid == 1 && if_id.pc == 0 && if_id.instr == prog[0], "IF: fetch PC=0");
  CHECK(g_if.pc == 4, "IF: PC advances to 4");

  /* Stall holds PC and IF/ID */
  if_step(&g_if, &g_bp, &if_id, 1, 0, 0, 0);
  CHECK(g_if.pc == 4 && if_id.pc == 0 && g_if.stall_count == 1, "IF: stall holds PC & IF/ID");

  /* Flush injects NOP bubble */
  if_step(&g_if, &g_bp, &if_id, 0, 1, 0, 0);
  CHECK(if_id.valid == 0 && if_id.instr == ARCH_NOP_INSTR && g_if.flush_count == 1,
        "IF: flush injects NOP bubble");

  /* Redirect sets PC and flushes IF/ID */
  if_step(&g_if, &g_bp, &if_id, 0, 0, 1, 0x0C);
  CHECK(g_if.pc == 0x0C && if_id.valid == 0, "IF: redirect updates PC to 0x0C");

  /* Fetch from redirected address */
  if_step(&g_if, &g_bp, &if_id, 0, 0, 0, 0);
  CHECK(if_id.valid == 1 && if_id.instr == prog[3], "IF: fetch after redirect gets EBREAK");

  ARCH_PRINTF("[Module 01 - IF Stage]          %s\n",
              (g_checks_failed == before) ? "PASS" : "FAIL");
}

/* ================= Module 2: ID Stage Testbench ================= */
static void
test_mod02_id_stage(void)
{
  int before = g_checks_failed;
  arch_u8 rs1, rs2, rd;
  arch_s32 imm;
  ControlSignals ctrl;

  /* R-type SUB */
  id_decode_control(RV_SUB(5, 3, 4), &rs1, &rs2, &rd, &imm, &ctrl);
  CHECK(rd == 5 && rs1 == 3 && rs2 == 4 && ctrl.reg_write && !ctrl.alu_src &&
            ctrl.alu_op == ALU_OP_SUB,
        "ID: R-type SUB decode");

  /* I-type negative immediate ADDI x7, x2, -16 */
  id_decode_control(RV_ADDI(7, 2, -16), &rs1, &rs2, &rd, &imm, &ctrl);
  CHECK(rd == 7 && rs1 == 2 && imm == -16 && ctrl.alu_src && ctrl.alu_op == ALU_OP_ADD,
        "ID: I-type negative sign-extension");

  /* S-type SW x6, -8(x2) */
  id_decode_control(RV_SW(6, 2, -8), &rs1, &rs2, &rd, &imm, &ctrl);
  CHECK(rs1 == 2 && rs2 == 6 && imm == -8 && ctrl.mem_write && ctrl.mem_size == MEM_SIZE_WORD,
        "ID: S-type SW decode & sign-extension");

  /* B-type BNE x1, x2, -12 */
  id_decode_control(RV_BNE(1, 2, -12), &rs1, &rs2, &rd, &imm, &ctrl);
  CHECK(rs1 == 1 && rs2 == 2 && imm == -12 && ctrl.branch && ctrl.br_cond == BR_NE,
        "ID: B-type BNE decode & negative offset");

  /* U-type LUI x10, 0x12345000 */
  id_decode_control(RV_LUI(10, 0x12345000u), &rs1, &rs2, &rd, &imm, &ctrl);
  CHECK(rd == 10 && (arch_u32)imm == 0x12345000u && ctrl.lui && ctrl.reg_write,
        "ID: U-type LUI decode");

  /* J-type JAL x1, -20 */
  id_decode_control(RV_JAL(1, -20), &rs1, &rs2, &rd, &imm, &ctrl);
  CHECK(rd == 1 && imm == -20 && ctrl.jump && !ctrl.jalr && ctrl.reg_write,
        "ID: J-type JAL decode & negative offset");

  /* Illegal opcode detection */
  id_decode_control(0xFFFFFFFFu, &rs1, &rs2, &rd, &imm, &ctrl);
  CHECK(ctrl.illegal == 1, "ID: detects illegal instruction");

  ARCH_PRINTF("[Module 02 - ID Stage & Control] %s\n",
              (g_checks_failed == before) ? "PASS" : "FAIL");
}

/* ================= Module 3: Register File Testbench ================= */
static void
test_mod03_regfile(void)
{
  int before = g_checks_failed;
  RegFile rf;
  regfile_init(&rf);

  CHECK(regfile_peek(&rf, 2) == ARCH_DMEM_BYTES, "RegFile: sp (x2) initialized");

  /* Hardwired x0 == 0 protection */
  regfile_write(&rf, 0, 0xDEADBEEFu);
  CHECK(regfile_read(&rf, 0) == 0 && rf.zero_writes_ignored == 1,
        "RegFile: x0 remains 0 and write ignored");

  /* Normal read/write */
  regfile_write(&rf, 10, 42);
  regfile_write(&rf, 31, 0xCAFEBABEu);
  CHECK(regfile_read(&rf, 10) == 42 && regfile_read(&rf, 31) == 0xCAFEBABEu,
        "RegFile: normal write & dual-port read");

  /* Same-cycle WB-to-ID bypass */
  arch_u32 bypassed = regfile_read_with_bypass(&rf, 10, 1, 10, 999);
  CHECK(bypassed == 999 && rf.wb_bypass_count == 1, "RegFile: WB-to-ID internal bypass");
  CHECK(regfile_read_with_bypass(&rf, 0, 1, 0, 999) == 0, "RegFile: bypass respects x0==0");

  /* ABI name check */
  CHECK(regfile_abi_name(0)[0] == 'z' && regfile_abi_name(10)[0] == 'a',
        "RegFile: ABI register naming");

  ARCH_PRINTF("[Module 03 - 32x32 RegFile]      %s\n",
              (g_checks_failed == before) ? "PASS" : "FAIL");
}

/* ================= Module 4: EX Stage & ALU Testbench ================= */
static void
test_mod04_ex_stage(void)
{
  int before = g_checks_failed;

  AluOutput r;
  r = ex_alu_compute(ALU_OP_ADD, 0x7FFFFFFFu, 1u);
  CHECK(r.result == 0x80000000u && r.overflow == 1 && r.neg == 1 && r.carry == 0,
        "EX/ALU: signed overflow flag on ADD");

  r = ex_alu_compute(ALU_OP_ADD, 0xFFFFFFFFu, 1u);
  CHECK(r.result == 0u && r.zero == 1 && r.carry == 1, "EX/ALU: carry & zero flags on ADD");

  r = ex_alu_compute(ALU_OP_SUB, 25, 40);
  CHECK((arch_s32)r.result == -15 && r.neg == 1, "EX/ALU: SUB negative result");

  r = ex_alu_compute(ALU_OP_SRA, 0x80000000u, 4);
  CHECK(r.result == 0xF8000000u, "EX/ALU: arithmetic right shift sign-fill");

  r = ex_alu_compute(ALU_OP_SRL, 0x80000000u, 4);
  CHECK(r.result == 0x08000000u, "EX/ALU: logical right shift zero-fill");

  r = ex_alu_compute(ALU_OP_SLT, (arch_u32)-5, 3);
  CHECK(r.result == 1, "EX/ALU: signed SLT (-5 < 3)");

  r = ex_alu_compute(ALU_OP_SLTU, (arch_u32)-5, 3);
  CHECK(r.result == 0, "EX/ALU: unsigned SLTU (0xFFFFFFFB < 3 is false)");

  /* All 6 branch comparators */
  CHECK(ex_eval_branch(BR_EQ, 7, 7) == 1 && ex_eval_branch(BR_NE, 7, 8) == 1,
        "EX/Branch: BEQ & BNE");
  CHECK(ex_eval_branch(BR_LT, (arch_u32)-1, 1) == 1 &&
            ex_eval_branch(BR_GE, 5, 5) == 1,
        "EX/Branch: signed BLT & BGE");
  CHECK(ex_eval_branch(BR_LTU, 1, (arch_u32)-1) == 1 &&
            ex_eval_branch(BR_GEU, (arch_u32)-1, 1) == 1,
        "EX/Branch: unsigned BLTU & BGEU");

  ARCH_PRINTF("[Module 04 - EX Stage & ALU]     %s\n",
              (g_checks_failed == before) ? "PASS" : "FAIL");
}

/* ================= Module 5: MEM Stage Testbench ================= */
static void
test_mod05_mem_stage(void)
{
  int before = g_checks_failed;
  MEMStage ms;
  EX_MEM_Reg ex_mem;
  MEM_WB_Reg mem_wb;

  mem_init(&ms);
  /* 1-cycle latency cache for deterministic unit verification */
  cache_init(&g_cache, 8, 2, 16, CACHE_WRITE_BACK, 1, 1);

  /* Store word 0x123480FE at addr 16 */
  arch_zero(&ex_mem, sizeof(ex_mem));
  ex_mem.valid = 1;
  ex_mem.alu_result = 16;
  ex_mem.store_val = 0x123480FEu;
  ex_mem.ctrl.mem_write = 1;
  ex_mem.ctrl.mem_size = MEM_SIZE_WORD;
  CHECK(mem_step(&ms, &g_cache, &ex_mem, &mem_wb) == 0 && ms.store_count == 1,
        "MEM: SW writes word");

  /* Signed LB of 0xFE -> -2 (0xFFFFFFFE) */
  arch_zero(&ex_mem, sizeof(ex_mem));
  ex_mem.valid = 1;
  ex_mem.alu_result = 16;
  ex_mem.ctrl.mem_read = 1;
  ex_mem.ctrl.mem_size = MEM_SIZE_BYTE;
  ex_mem.ctrl.mem_unsigned = 0;
  mem_step(&ms, &g_cache, &ex_mem, &mem_wb);
  CHECK(mem_wb.mem_data == 0xFFFFFFFEu, "MEM: LB sign-extends 0xFE to -2");

  /* Unsigned LBU of 0xFE -> 0x000000FE */
  ex_mem.ctrl.mem_unsigned = 1;
  mem_step(&ms, &g_cache, &ex_mem, &mem_wb);
  CHECK(mem_wb.mem_data == 0x000000FEu, "MEM: LBU zero-extends 0xFE");

  /* Signed LH of 0x80FE -> 0xFFFF80FE */
  ex_mem.ctrl.mem_size = MEM_SIZE_HALF;
  ex_mem.ctrl.mem_unsigned = 0;
  mem_step(&ms, &g_cache, &ex_mem, &mem_wb);
  CHECK(mem_wb.mem_data == 0xFFFF80FEu, "MEM: LH sign-extends halfword");

  /* Out-of-bounds fault detection */
  ex_mem.alu_result = ARCH_DMEM_BYTES + 4;
  ex_mem.ctrl.mem_size = MEM_SIZE_WORD;
  mem_step(&ms, &g_cache, &ex_mem, &mem_wb);
  CHECK(ms.fault_count == 1, "MEM: detects out-of-bounds fault");

  ARCH_PRINTF("[Module 05 - MEM Stage]          %s\n",
              (g_checks_failed == before) ? "PASS" : "FAIL");
}

/* ================= Module 6: WB Stage Testbench ================= */
static void
test_mod06_wb_stage(void)
{
  int before = g_checks_failed;
  WBStage wb;
  RegFile rf;
  MEM_WB_Reg mwb;

  wb_init(&wb);
  regfile_init(&rf);

  /* ALU result write-back */
  arch_zero(&mwb, sizeof(mwb));
  mwb.valid = 1;
  mwb.rd = 5;
  mwb.alu_result = 1234;
  mwb.ctrl.reg_write = 1;
  wb_step(&wb, &rf, &mwb);
  CHECK(regfile_peek(&rf, 5) == 1234 && wb.retired_count == 1, "WB: commits ALU result");

  /* Load data write-back (mem_to_reg) */
  arch_zero(&mwb, sizeof(mwb));
  mwb.valid = 1;
  mwb.rd = 6;
  mwb.alu_result = 0x100;
  mwb.mem_data = 0xABCD;
  mwb.ctrl.reg_write = 1;
  mwb.ctrl.mem_to_reg = 1;
  wb_step(&wb, &rf, &mwb);
  CHECK(regfile_peek(&rf, 6) == 0xABCD, "WB: selects mem_data on mem_to_reg");

  /* Jump link address write-back (PC+4) */
  arch_zero(&mwb, sizeof(mwb));
  mwb.valid = 1;
  mwb.rd = 1;
  mwb.pc_plus4 = 0x44;
  mwb.ctrl.reg_write = 1;
  mwb.ctrl.jump = 1;
  wb_step(&wb, &rf, &mwb);
  CHECK(regfile_peek(&rf, 1) == 0x44, "WB: selects PC+4 link address on JAL/JALR");

  /* Halt detection */
  arch_zero(&mwb, sizeof(mwb));
  mwb.valid = 1;
  mwb.ctrl.halt = 1;
  wb_step(&wb, &rf, &mwb);
  CHECK(wb.halted == 1 && wb.retired_count == 4, "WB: sets halted flag on EBREAK");

  ARCH_PRINTF("[Module 06 - WB Stage]           %s\n",
              (g_checks_failed == before) ? "PASS" : "FAIL");
}

/* ================= Module 7: Hazard Detection Testbench ================= */
static void
test_mod07_hazard_unit(void)
{
  int before = g_checks_failed;
  HazardUnit hu;
  IF_ID_Reg if_id;
  ID_EX_Reg id_ex;

  hazard_init(&hu);
  arch_zero(&if_id, sizeof(if_id));
  arch_zero(&id_ex, sizeof(id_ex));

  /* Load-Use hazard: LW x5 in ID/EX followed by ADD x6, x5, x2 in IF/ID */
  id_ex.valid = 1;
  id_ex.ctrl.mem_read = 1;
  id_ex.rd = 5;
  if_id.valid = 1;
  if_id.instr = RV_ADD(6, 5, 2);

  hazard_detect(&hu, &if_id, &id_ex, 0, 0);
  CHECK(hu.stall_if == 1 && hu.stall_id == 1 && hu.flush_id_ex == 1 && hu.load_use_stalls == 1,
        "Hazard: detects Load-Use hazard and inserts bubble");

  /* No stall if rd == x0 */
  id_ex.rd = 0;
  hazard_detect(&hu, &if_id, &id_ex, 0, 0);
  CHECK(hu.stall_if == 0 && hu.flush_id_ex == 0, "Hazard: ignores load into x0");

  /* Control hazard flush on misprediction */
  id_ex.rd = 5;
  hazard_detect(&hu, &if_id, &id_ex, 1, 0);
  CHECK(hu.flush_if_id == 1 && hu.flush_id_ex == 1 && hu.control_flushes == 1,
        "Hazard: flushes IF/ID & ID/EX on control misprediction");

  /* Cache miss stall takes top priority */
  hazard_detect(&hu, &if_id, &id_ex, 1, 1);
  CHECK(hu.stall_all == 1 && hu.cache_stalls == 1 && hu.flush_if_id == 0,
        "Hazard: cache miss freezes full pipeline with top priority");

  ARCH_PRINTF("[Module 07 - Hazard Detection]   %s\n",
              (g_checks_failed == before) ? "PASS" : "FAIL");
}

/* ================= Module 8: Forwarding Unit Testbench ================= */
static void
test_mod08_forwarding_unit(void)
{
  int before = g_checks_failed;
  ForwardingUnit fu;
  ID_EX_Reg id_ex;
  EX_MEM_Reg ex_mem;
  MEM_WB_Reg mem_wb;

  forwarding_init(&fu);
  arch_zero(&id_ex, sizeof(id_ex));
  arch_zero(&ex_mem, sizeof(ex_mem));
  arch_zero(&mem_wb, sizeof(mem_wb));

  id_ex.valid = 1;
  id_ex.rs1 = 3;
  id_ex.rs2 = 4;

  /* Double hazard on rs1 (both EX/MEM and MEM/WB write x3): EX/MEM MUST win! */
  ex_mem.valid = 1;
  ex_mem.ctrl.reg_write = 1;
  ex_mem.rd = 3;

  mem_wb.valid = 1;
  mem_wb.ctrl.reg_write = 1;
  mem_wb.rd = 3;

  forwarding_resolve(&fu, &id_ex, &ex_mem, &mem_wb);
  CHECK(fu.fwd_a == FWD_FROM_EX_MEM && fu.fwd_b == FWD_NONE,
        "Forwarding: EX/MEM overrides MEM/WB on double hazard");

  /* Separate EX/MEM -> rs1 and MEM/WB -> rs2 */
  mem_wb.rd = 4;
  forwarding_resolve(&fu, &id_ex, &ex_mem, &mem_wb);
  CHECK(fu.fwd_a == FWD_FROM_EX_MEM && fu.fwd_b == FWD_FROM_MEM_WB,
        "Forwarding: simultaneous EX->rs1 and MEM->rs2");

  /* x0 is never forwarded */
  id_ex.rs1 = 0;
  ex_mem.rd = 0;
  forwarding_resolve(&fu, &id_ex, &ex_mem, &mem_wb);
  CHECK(fu.fwd_a == FWD_NONE, "Forwarding: x0 protected from forwarding");

  ARCH_PRINTF("[Module 08 - Forwarding Unit]    %s\n",
              (g_checks_failed == before) ? "PASS" : "FAIL");
}

/* ================= Module 9: Branch Predictor Testbench ================= */
static void
test_mod09_branch_predictor(void)
{
  int before = g_checks_failed;
  arch_u8 taken = 0;
  arch_u32 target = 0;

  /* 2-bit saturating bimodal counter + BTB test */
  bp_init(&g_bp, BP_TWO_BIT_BIMODAL);
  bp_predict(&g_bp, 0x10, &taken, &target);
  CHECK(taken == 0, "BP: starts Weakly Not Taken (predicts NT)");

  /* Train taken once: WNT(1) -> WT(2), BTB populated with 0x40 */
  bp_update(&g_bp, 0x10, 1, 0x40, 0);
  bp_predict(&g_bp, 0x10, &taken, &target);
  CHECK(taken == 1 && target == 0x40, "BP: transitions WNT->WT and hits BTB target 0x40");

  /* Train taken twice more: WT(2) -> ST(3) -> ST(3) saturated */
  bp_update(&g_bp, 0x10, 1, 0x40, 1);
  bp_update(&g_bp, 0x10, 1, 0x40, 1);

  /* Single not-taken (loop exit): ST(3) -> WT(2) -> hysteresis keeps Taken! */
  bp_update(&g_bp, 0x10, 0, 0x14, 0);
  bp_predict(&g_bp, 0x10, &taken, &target);
  CHECK(taken == 1 && target == 0x40, "BP: 2-bit hysteresis stays Taken after 1 NT");

  /* Second not-taken: WT(2) -> WNT(1) -> now predicts Not Taken */
  bp_update(&g_bp, 0x10, 0, 0x14, 0);
  bp_predict(&g_bp, 0x10, &taken, &target);
  CHECK(taken == 0, "BP: transitions WT->WNT after second NT");

  /* Static Not-Taken mode always predicts NT */
  bp_init(&g_bp, BP_STATIC_NOT_TAKEN);
  bp_update(&g_bp, 0x20, 1, 0x80, 0);
  bp_predict(&g_bp, 0x20, &taken, &target);
  CHECK(taken == 0, "BP: Static Not-Taken ignores training");

  ARCH_PRINTF("[Module 09 - Branch Predictor]   %s\n",
              (g_checks_failed == before) ? "PASS" : "FAIL");
}

/* ================= Module 10: L1 Cache Controller Testbench ================= */
static void
test_mod10_cache(void)
{
  int before = g_checks_failed;
  arch_u32 val = 0, lat = 0;

  /* 4 sets, 2 ways, 16-byte blocks (total 128B), Write-Back, hit=1, miss=5 */
  CHECK(cache_init(&g_cache, 4, 2, 16, CACHE_WRITE_BACK, 1, 5) == 0,
        "Cache: init 4-set 2-way 16B Write-Back");

  /* Seed backing DMEM */
  cache_mem_write_word_direct(&g_cache, 0x00, 0x11111111u);
  cache_mem_write_word_direct(&g_cache, 0x04, 0x22222222u);
  cache_mem_write_word_direct(&g_cache, 0x40, 0x33333333u); /* maps to set 0 */
  cache_mem_write_word_direct(&g_cache, 0x80, 0x44444444u); /* maps to set 0 */

  /* Cold miss at 0x00 brings in 16-byte block [0x00..0x0F] */
  cache_read(&g_cache, 0x00, 4, &val, &lat);
  CHECK(val == 0x11111111u && lat == 5 && g_cache.misses == 1, "Cache: cold miss penalty=5");

  /* Spatial locality hit at 0x04 in same block */
  cache_read(&g_cache, 0x04, 4, &val, &lat);
  CHECK(val == 0x22222222u && lat == 1 && g_cache.hits == 1, "Cache: spatial locality hit=1");

  /* Write-back dirty update to 0x00 (way 0 of set 0) */
  cache_write(&g_cache, 0x00, 4, 0xAABBCCDDu, &lat);
  CHECK(lat == 1 && cache_mem_read_word_direct(&g_cache, 0x00) == 0x11111111u,
        "Cache: Write-Back defers DMEM update until eviction/flush");

  /* Fill way 1 of set 0 with 0x40 */
  cache_read(&g_cache, 0x40, 4, &val, &lat);
  CHECK(val == 0x33333333u && lat == 5, "Cache: fills way 1 of set 0");

  /* Touch 0x40 again so way 0 (0x00, dirty) becomes LRU victim */
  cache_read(&g_cache, 0x40, 4, &val, &lat);
  CHECK(lat == 1, "Cache: way 1 becomes MRU");

  /* Load 0x80 into set 0 -> MUST evict LRU dirty way 0 (0x00) and write it back to DMEM! */
  cache_read(&g_cache, 0x80, 4, &val, &lat);
  CHECK(val == 0x44444444u && g_cache.evictions == 1 && g_cache.writebacks == 1 &&
            cache_mem_read_word_direct(&g_cache, 0x00) == 0xAABBCCDDu,
        "Cache: LRU evicts dirty way 0 and writes back to DMEM");

  /* Write-Through mode updates DMEM immediately */
  cache_init(&g_cache, 4, 1, 16, CACHE_WRITE_THROUGH, 1, 4);
  cache_write(&g_cache, 0x10, 4, 0x55667788u, &lat);
  CHECK(cache_mem_read_word_direct(&g_cache, 0x10) == 0x55667788u,
        "Cache: Write-Through immediately updates backing DMEM");

  ARCH_PRINTF("[Module 10 - L1 Data Cache]      %s\n",
              (g_checks_failed == before) ? "PASS" : "FAIL");
}

/* ================= Full 5-Stage Pipeline Integration Tests ================= */
static void
test_pipeline_integration(void)
{
  int before = g_checks_failed;
  CpuConfig cfg = cpu_default_config();

  /* 1. Fibonacci(10) == 55 */
  cpu_init(&g_cpu, &cfg);
  cpu_load_demo(&g_cpu, PROG_FIBONACCI);
  cpu_run(&g_cpu, 1000);
  CHECK(g_cpu.halted == 1 && regfile_peek(&g_cpu.regfile, 10) == 55 &&
            cache_mem_read_word_direct(&g_cpu.cache, 0) == 55,
        "Pipeline: Fibonacci(10) == 55 in a0 & DMEM[0]");

  /* 2. Hazard & Forwarding stress program */
  cpu_init(&g_cpu, &cfg);
  cpu_load_demo(&g_cpu, PROG_HAZARD_DEMO);
  cpu_run(&g_cpu, 500);
  CHECK(g_cpu.halted == 1 && regfile_peek(&g_cpu.regfile, 10) == 60,
        "Pipeline: Hazard/Forwarding demo computes a0 == 60");
  CHECK(g_cpu.hazard.load_use_stalls >= 1 && g_cpu.forwarding.ex_mem_forwards >= 2 &&
            g_cpu.forwarding.mem_wb_forwards >= 1,
        "Pipeline: verified real Load-Use stall + EX/MEM & MEM/WB forwarding");

  /* 3. Dynamic 2-bit Branch Predictor outperforms Static Not-Taken */
  CpuConfig cfg_static = cpu_default_config();
  cfg_static.bp_mode = BP_STATIC_NOT_TAKEN;
  cpu_init(&g_cpu, &cfg_static);
  cpu_load_demo(&g_cpu, PROG_BRANCH_LOOP);
  cpu_run(&g_cpu, 1000);

  CpuConfig cfg_dyn = cpu_default_config();
  cfg_dyn.bp_mode = BP_TWO_BIT_BIMODAL;
  cpu_init(&g_cpu2, &cfg_dyn);
  cpu_load_demo(&g_cpu2, PROG_BRANCH_LOOP);
  cpu_run(&g_cpu2, 1000);

  CHECK(regfile_peek(&g_cpu.regfile, 10) == 210 &&
            regfile_peek(&g_cpu2.regfile, 10) == 210,
        "Pipeline: Branch loop sums 1..20 == 210 under both predictors");
  CHECK(g_cpu2.cycles < g_cpu.cycles && bp_accuracy_x100(&g_cpu2.bpred) >= 8500,
        "Pipeline: 2-bit Dynamic BP beats Static NT in cycles & achieves >=85% accuracy");

  /* 4. L1 Cache locality benchmark */
  cpu_init(&g_cpu, &cfg);
  cpu_load_demo(&g_cpu, PROG_CACHE_DEMO);
  cpu_run(&g_cpu, 2000);
  CHECK(g_cpu.halted == 1 && regfile_peek(&g_cpu.regfile, 10) == 272,
        "Pipeline: Cache demo computes 2*sum(1..16) == 272");
  CHECK(cache_hit_rate_x100(&g_cpu.cache) >= 8500,
        "Pipeline: L1 Cache achieves >= 85% hit rate on sequential reuse");

  /* 5. Subroutine call & return (JAL / JALR / LUI / AUIPC) */
  const arch_u32 sub_prog[] = {
    RV_LUI(5, 0x00001000u),  /* 0x00: x5 = 4096 */
    RV_ADDI(11, 0, 20),      /* 0x04: a1 = 20 */
    RV_JAL(1, 12),           /* 0x08: call double_fn at 0x14, ra = 0x0C */
    RV_ADD(10, 10, 5),       /* 0x0C: a0 = 40 + 4096 = 4136 */
    RV_EBREAK(),             /* 0x10: halt */
    /* double_fn (0x14): */
    RV_ADD(10, 11, 11),      /* 0x14: a0 = a1 + a1 = 40 */
    RV_JALR(0, 1, 0)         /* 0x18: return to ra (0x0C) */
  };
  cpu_init(&g_cpu, &cfg);
  cpu_load_program(&g_cpu, sub_prog, sizeof(sub_prog) / sizeof(sub_prog[0]));
  cpu_run(&g_cpu, 500);
  CHECK(g_cpu.halted == 1 && regfile_peek(&g_cpu.regfile, 10) == 4136 &&
            regfile_peek(&g_cpu.regfile, 1) == 0x0C,
        "Pipeline: JAL/JALR subroutine call/return + LUI");

  ARCH_PRINTF("[Integration - 5-Stage Pipeline] %s\n",
              (g_checks_failed == before) ? "PASS" : "FAIL");
}

int
arch_run_all_tests(void)
{
  g_checks_passed = 0;
  g_checks_failed = 0;

  ARCH_PRINTF("============================================================\n");
  ARCH_PRINTF("  32-bit Pipelined RISC-V Architecture - 10-Module Testbench\n");
  ARCH_PRINTF("============================================================\n");

  test_mod01_if_stage();
  test_mod02_id_stage();
  test_mod03_regfile();
  test_mod04_ex_stage();
  test_mod05_mem_stage();
  test_mod06_wb_stage();
  test_mod07_hazard_unit();
  test_mod08_forwarding_unit();
  test_mod09_branch_predictor();
  test_mod10_cache();
  test_pipeline_integration();

  ARCH_PRINTF("------------------------------------------------------------\n");
  ARCH_PRINTF("  Total Checks: %d | Passed: %d | Failed: %d\n",
              g_checks_passed + g_checks_failed, g_checks_passed, g_checks_failed);
  ARCH_PRINTF("============================================================\n");

  return g_checks_failed;
}
