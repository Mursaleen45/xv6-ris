#ifndef ARCH_TYPES_H
#define ARCH_TYPES_H

/*
 * Freestanding-compatible fixed-width types so all 10 modules compile cleanly
 * both inside xv6-riscv (no libc) and under native host GCC testbenches.
 */
typedef unsigned char      arch_u8;
typedef signed char        arch_s8;
typedef unsigned short     arch_u16;
typedef signed short       arch_s16;
typedef unsigned int       arch_u32;
typedef signed int         arch_s32;
typedef unsigned long long arch_u64;
typedef signed long long   arch_s64;

/* Hardware sizing constants */
#define ARCH_IMEM_WORDS      256
#define ARCH_DMEM_BYTES      4096
#define ARCH_NUM_REGS        32
#define ARCH_BP_ENTRIES      64
#define ARCH_CACHE_MAX_SETS  64
#define ARCH_CACHE_MAX_WAYS  4
#define ARCH_CACHE_MAX_BLK   16

#define ARCH_NOP_INSTR       0x00000013u /* ADDI x0, x0, 0 */

/* ALU operation codes (Module 4) */
typedef enum {
  ALU_OP_NOP = 0,
  ALU_OP_ADD,
  ALU_OP_SUB,
  ALU_OP_AND,
  ALU_OP_OR,
  ALU_OP_XOR,
  ALU_OP_SLL,
  ALU_OP_SRL,
  ALU_OP_SRA,
  ALU_OP_SLT,
  ALU_OP_SLTU,
  ALU_OP_PASS_B
} AluOp;

/* Branch condition codes (RV32I funct3 for B-type) */
typedef enum {
  BR_NONE = 0,
  BR_EQ,
  BR_NE,
  BR_LT,
  BR_GE,
  BR_LTU,
  BR_GEU
} BranchCond;

/* Memory transfer width (Module 5) */
typedef enum {
  MEM_SIZE_NONE = 0,
  MEM_SIZE_BYTE = 1,
  MEM_SIZE_HALF = 2,
  MEM_SIZE_WORD = 4
} MemSize;

/* Forwarding mux selection (Module 8) */
typedef enum {
  FWD_NONE        = 0,
  FWD_FROM_EX_MEM = 1,
  FWD_FROM_MEM_WB = 2
} ForwardSel;

/* Branch Predictor operating modes (Module 9) */
typedef enum {
  BP_STATIC_NOT_TAKEN = 0,
  BP_ONE_BIT          = 1,
  BP_TWO_BIT_BIMODAL  = 2
} BranchPredMode;

/* Cache write policy (Module 10) */
typedef enum {
  CACHE_WRITE_BACK    = 0,
  CACHE_WRITE_THROUGH = 1
} CacheWritePolicy;

/* Decoded control signals (Module 2 -> EX/MEM/WB) */
typedef struct {
  arch_u8    reg_write;
  arch_u8    mem_read;
  arch_u8    mem_write;
  arch_u8    mem_to_reg;
  arch_u8    alu_src;      /* 1 = use immediate, 0 = use rs2 */
  arch_u8    branch;
  arch_u8    jump;         /* JAL or JALR */
  arch_u8    jalr;         /* 1 = target is rs1 + imm */
  arch_u8    lui;          /* 1 = ALU operand A forced to 0 */
  arch_u8    auipc;        /* 1 = ALU operand A forced to PC */
  arch_u8    mem_unsigned; /* 1 = LBU / LHU zero-extend */
  arch_u8    halt;         /* EBREAK / ECALL stops simulation */
  arch_u8    illegal;      /* Unrecognized instruction */
  AluOp      alu_op;
  BranchCond br_cond;
  MemSize    mem_size;
} ControlSignals;

/* ================= Pipeline Stage Registers ================= */

/* IF/ID Pipeline Register */
typedef struct {
  arch_u8  valid;
  arch_u32 pc;
  arch_u32 pc_plus4;
  arch_u32 instr;
  arch_u8  pred_taken;
  arch_u32 pred_target;
} IF_ID_Reg;

/* ID/EX Pipeline Register */
typedef struct {
  arch_u8        valid;
  arch_u32       pc;
  arch_u32       pc_plus4;
  arch_u32       instr;
  arch_u8        rs1;
  arch_u8        rs2;
  arch_u8        rd;
  arch_u32       rs1_val;
  arch_u32       rs2_val;
  arch_s32       imm;
  arch_u8        pred_taken;
  arch_u32       pred_target;
  ControlSignals ctrl;
} ID_EX_Reg;

/* EX/MEM Pipeline Register */
typedef struct {
  arch_u8        valid;
  arch_u32       pc;
  arch_u32       pc_plus4;
  arch_u32       instr;
  arch_u8        rd;
  arch_u32       alu_result;
  arch_u32       store_val;
  arch_u8        alu_zero;
  arch_u8        alu_neg;
  arch_u8        alu_carry;
  arch_u8        alu_overflow;
  arch_u8        branch_taken;
  arch_u32       branch_target;
  arch_u8        mispredicted;
  ControlSignals ctrl;
} EX_MEM_Reg;

/* MEM/WB Pipeline Register */
typedef struct {
  arch_u8        valid;
  arch_u32       pc;
  arch_u32       pc_plus4;
  arch_u32       instr;
  arch_u8        rd;
  arch_u32       alu_result;
  arch_u32       mem_data;
  ControlSignals ctrl;
} MEM_WB_Reg;

/* ================= Module State Structs ================= */

/* Module 1: Instruction Fetch Unit */
typedef struct {
  arch_u32 pc;
  arch_u32 imem[ARCH_IMEM_WORDS];
  arch_u32 prog_words;
  arch_u32 fetched_count;
  arch_u32 stall_count;
  arch_u32 flush_count;
} IFStage;

/* Module 2: Instruction Decode Unit */
typedef struct {
  arch_u32 decoded_count;
  arch_u32 illegal_count;
} IDStage;

/* Module 3: 32x32 Register File */
typedef struct {
  arch_u32 regs[ARCH_NUM_REGS];
  arch_u32 read_count;
  arch_u32 write_count;
  arch_u32 zero_writes_ignored;
  arch_u32 wb_bypass_count;
} RegFile;

/* Module 4: Execute / ALU Unit */
typedef struct {
  arch_u32 alu_ops_count;
  arch_u32 branches_eval;
  arch_u32 branches_taken;
  arch_u32 jumps_eval;
} EXStage;

/* Module 5: Memory Access Stage */
typedef struct {
  arch_u32 load_count;
  arch_u32 store_count;
  arch_u32 bytes_read;
  arch_u32 bytes_written;
  arch_u32 pending_stall_cycles;
  arch_u8  miss_active;
  arch_u32 pending_load_val;
  arch_u32 fault_count;
} MEMStage;

/* Module 6: Write Back Stage */
typedef struct {
  arch_u32 retired_count;
  arch_u32 reg_commits;
  arch_u8  halted;
} WBStage;

/* Module 7: Hazard Detection Unit */
typedef struct {
  arch_u8  stall_if;
  arch_u8  stall_id;
  arch_u8  stall_all;
  arch_u8  flush_if_id;
  arch_u8  flush_id_ex;
  arch_u32 load_use_stalls;
  arch_u32 control_flushes;
  arch_u32 cache_stalls;
} HazardUnit;

/* Module 8: Data Forwarding Unit */
typedef struct {
  ForwardSel fwd_a;
  ForwardSel fwd_b;
  arch_u32   ex_mem_forwards;
  arch_u32   mem_wb_forwards;
} ForwardingUnit;

/* Module 9: Dynamic Branch Predictor + BTB */
typedef struct {
  arch_u8  valid;
  arch_u32 tag;
  arch_u32 target;
} BTBEntry;

typedef struct {
  BranchPredMode mode;
  arch_u8        pht[ARCH_BP_ENTRIES]; /* 0..3 for 2-bit, 0..1 for 1-bit */
  BTBEntry       btb[ARCH_BP_ENTRIES];
  arch_u32       predictions;
  arch_u32       correct;
  arch_u32       mispredictions;
  arch_u32       btb_hits;
  arch_u32       btb_misses;
} BranchPredictor;

/* Module 10: L1 Data Cache + Backing Main Memory */
typedef struct {
  arch_u8  valid;
  arch_u8  dirty;
  arch_u32 tag;
  arch_u32 lru_tick;
  arch_u8  data[ARCH_CACHE_MAX_BLK];
} CacheLine;

typedef struct {
  arch_u32         num_sets;
  arch_u32         num_ways;
  arch_u32         block_size;
  arch_u32         hit_latency;
  arch_u32         miss_penalty;
  CacheWritePolicy write_policy;
  arch_u32         lru_clock;
  CacheLine        sets[ARCH_CACHE_MAX_SETS][ARCH_CACHE_MAX_WAYS];
  arch_u8          mem[ARCH_DMEM_BYTES];
  arch_u32         reads;
  arch_u32         writes;
  arch_u32         hits;
  arch_u32         misses;
  arch_u32         evictions;
  arch_u32         writebacks;
} L1Cache;

/* Top-Level 5-Stage Pipelined RISC-V Processor */
typedef struct {
  /* The 10 Hardware Architecture Modules */
  IFStage         if_unit;      /* Module 1 */
  IDStage         id_unit;      /* Module 2 */
  RegFile         regfile;      /* Module 3 */
  EXStage         ex_unit;      /* Module 4 */
  MEMStage        mem_unit;     /* Module 5 */
  WBStage         wb_unit;      /* Module 6 */
  HazardUnit      hazard;       /* Module 7 */
  ForwardingUnit  forwarding;   /* Module 8 */
  BranchPredictor bpred;        /* Module 9 */
  L1Cache         cache;        /* Module 10 */

  /* Inter-stage Pipeline Registers */
  IF_ID_Reg       if_id;
  ID_EX_Reg       id_ex;
  EX_MEM_Reg      ex_mem;
  MEM_WB_Reg      mem_wb;

  /* Global Cycle Counter */
  arch_u32        cycles;
  arch_u8         halted;
} RiscvPipelineCPU;

/* Freestanding memory zero helper */
static inline void
arch_zero(void *dst, arch_u32 n)
{
  arch_u8 *p = (arch_u8 *)dst;
  for (arch_u32 i = 0; i < n; i++) {
    p[i] = 0;
  }
}

#endif /* ARCH_TYPES_H */
