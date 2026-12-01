#include "arch/mod04_ex_stage.h"
#include "arch/mod09_branch_predictor.h"

void
ex_init(EXStage *stage)
{
  arch_zero(stage, sizeof(*stage));
}

AluOutput
ex_alu_compute(AluOp op, arch_u32 a, arch_u32 b)
{
  AluOutput out;
  arch_zero(&out, sizeof(out));

  arch_u32 shamt = b & 0x1Fu;
  switch (op) {
    case ALU_OP_ADD: {
      arch_u64 wide = (arch_u64)a + (arch_u64)b;
      out.result = (arch_u32)wide;
      out.carry = (wide >> 32) ? 1 : 0;
      out.overflow = (((a ^ out.result) & (b ^ out.result)) >> 31) & 1u;
      break;
    }
    case ALU_OP_SUB: {
      arch_u64 wide = (arch_u64)a - (arch_u64)b;
      out.result = (arch_u32)wide;
      out.carry = (a >= b) ? 1 : 0; /* no borrow */
      out.overflow = (((a ^ b) & (a ^ out.result)) >> 31) & 1u;
      break;
    }
    case ALU_OP_AND:
      out.result = a & b;
      break;
    case ALU_OP_OR:
      out.result = a | b;
      break;
    case ALU_OP_XOR:
      out.result = a ^ b;
      break;
    case ALU_OP_SLL:
      out.result = a << shamt;
      break;
    case ALU_OP_SRL:
      out.result = a >> shamt;
      break;
    case ALU_OP_SRA:
      out.result = (arch_u32)(((arch_s32)a) >> shamt);
      break;
    case ALU_OP_SLT:
      out.result = ((arch_s32)a < (arch_s32)b) ? 1u : 0u;
      break;
    case ALU_OP_SLTU:
      out.result = (a < b) ? 1u : 0u;
      break;
    case ALU_OP_PASS_B:
      out.result = b;
      break;
    case ALU_OP_NOP:
    default:
      out.result = 0;
      break;
  }

  out.zero = (out.result == 0) ? 1 : 0;
  out.neg  = (out.result >> 31) & 1u;
  return out;
}

arch_u8
ex_eval_branch(BranchCond cond, arch_u32 a, arch_u32 b)
{
  switch (cond) {
    case BR_EQ:  return (a == b) ? 1 : 0;
    case BR_NE:  return (a != b) ? 1 : 0;
    case BR_LT:  return ((arch_s32)a < (arch_s32)b) ? 1 : 0;
    case BR_GE:  return ((arch_s32)a >= (arch_s32)b) ? 1 : 0;
    case BR_LTU: return (a < b) ? 1 : 0;
    case BR_GEU: return (a >= b) ? 1 : 0;
    default:     return 0;
  }
}

static arch_u32
select_forwarded(ForwardSel sel, arch_u32 reg_val, arch_u32 ex_mem_val, arch_u32 mem_wb_val)
{
  if (sel == FWD_FROM_EX_MEM) return ex_mem_val;
  if (sel == FWD_FROM_MEM_WB) return mem_wb_val;
  return reg_val;
}

void
ex_step(EXStage *stage,
        BranchPredictor *bp,
        const ID_EX_Reg *id_ex_in,
        ForwardSel fwd_a,
        ForwardSel fwd_b,
        arch_u32 ex_mem_val,
        arch_u32 mem_wb_val,
        EX_MEM_Reg *ex_mem_out,
        arch_u8 stall)
{
  if (stall) {
    return;
  }

  if (!id_ex_in->valid) {
    arch_zero(ex_mem_out, sizeof(*ex_mem_out));
    ex_mem_out->instr = ARCH_NOP_INSTR;
    return;
  }

  /* Resolve forwarded rs1 and rs2 operands */
  arch_u32 op_rs1 = select_forwarded(fwd_a, id_ex_in->rs1_val, ex_mem_val, mem_wb_val);
  arch_u32 op_rs2 = select_forwarded(fwd_b, id_ex_in->rs2_val, ex_mem_val, mem_wb_val);

  /* Select ALU inputs A and B */
  arch_u32 alu_a = op_rs1;
  if (id_ex_in->ctrl.lui) {
    alu_a = 0;
  } else if (id_ex_in->ctrl.auipc) {
    alu_a = id_ex_in->pc;
  }

  arch_u32 alu_b = id_ex_in->ctrl.alu_src ? (arch_u32)id_ex_in->imm : op_rs2;

  AluOutput alu = ex_alu_compute(id_ex_in->ctrl.alu_op, alu_a, alu_b);
  if (id_ex_in->ctrl.alu_op != ALU_OP_NOP) {
    stage->alu_ops_count++;
  }

  /* Branch & Jump evaluation */
  arch_u8 taken = 0;
  arch_u32 target = id_ex_in->pc_plus4;
  arch_u8 mispredicted = 0;

  if (id_ex_in->ctrl.branch) {
    stage->branches_eval++;
    taken = ex_eval_branch(id_ex_in->ctrl.br_cond, op_rs1, op_rs2);
    if (taken) {
      stage->branches_taken++;
      target = (arch_u32)((arch_s32)id_ex_in->pc + id_ex_in->imm);
    } else {
      target = id_ex_in->pc_plus4;
    }

    if (taken != id_ex_in->pred_taken || (taken && target != id_ex_in->pred_target)) {
      mispredicted = 1;
    }
    if (bp) {
      bp_update(bp, id_ex_in->pc, taken, target, !mispredicted);
    }
  } else if (id_ex_in->ctrl.jump) {
    stage->jumps_eval++;
    taken = 1;
    if (id_ex_in->ctrl.jalr) {
      target = (arch_u32)((arch_s32)op_rs1 + id_ex_in->imm) & ~1u;
    } else {
      target = (arch_u32)((arch_s32)id_ex_in->pc + id_ex_in->imm);
    }
    if (!id_ex_in->pred_taken || target != id_ex_in->pred_target) {
      mispredicted = 1;
    }
    if (bp && !id_ex_in->ctrl.jalr) {
      bp_update(bp, id_ex_in->pc, 1, target, !mispredicted);
    }
  }

  ex_mem_out->valid         = 1;
  ex_mem_out->pc            = id_ex_in->pc;
  ex_mem_out->pc_plus4      = id_ex_in->pc_plus4;
  ex_mem_out->instr         = id_ex_in->instr;
  ex_mem_out->rd            = id_ex_in->rd;
  ex_mem_out->alu_result    = id_ex_in->ctrl.jump ? id_ex_in->pc_plus4 : alu.result;
  ex_mem_out->store_val     = op_rs2;
  ex_mem_out->alu_zero      = alu.zero;
  ex_mem_out->alu_neg       = alu.neg;
  ex_mem_out->alu_carry     = alu.carry;
  ex_mem_out->alu_overflow  = alu.overflow;
  ex_mem_out->branch_taken  = taken;
  ex_mem_out->branch_target = target;
  ex_mem_out->mispredicted  = mispredicted;
  ex_mem_out->ctrl          = id_ex_in->ctrl;
}
