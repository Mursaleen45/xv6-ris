#ifndef ARCH_MOD04_EX_STAGE_H
#define ARCH_MOD04_EX_STAGE_H

#include "arch/arch_types.h"

/*
 * Module 4: Execute Stage & 32-bit ALU (EX)
 * - 32-bit ALU with 12 RV32I operations and flags (Zero, Negative, Carry, Overflow)
 * - Branch condition evaluator for all 6 RV32I branches
 * - Forwarding muxes for rs1 and rs2
 * - Branch/Jump target calculator and misprediction detector
 */

typedef struct {
  arch_u32 result;
  arch_u8  zero;
  arch_u8  neg;
  arch_u8  carry;
  arch_u8  overflow;
} AluOutput;

void      ex_init(EXStage *stage);
AluOutput ex_alu_compute(AluOp op, arch_u32 a, arch_u32 b);
arch_u8   ex_eval_branch(BranchCond cond, arch_u32 a, arch_u32 b);
void      ex_step(EXStage *stage,
                  BranchPredictor *bp,
                  const ID_EX_Reg *id_ex_in,
                  ForwardSel fwd_a,
                  ForwardSel fwd_b,
                  arch_u32 ex_mem_val,
                  arch_u32 mem_wb_val,
                  EX_MEM_Reg *ex_mem_out,
                  arch_u8 stall);

#endif /* ARCH_MOD04_EX_STAGE_H */
