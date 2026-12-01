#include "arch/mod02_id_stage.h"
#include "arch/mod03_regfile.h"
#include "arch/riscv_asm.h"

static arch_s32
sign_extend(arch_u32 val, arch_u32 bits)
{
  arch_u32 sign_bit = 1u << (bits - 1u);
  if (val & sign_bit) {
    return (arch_s32)(val | (~0u << bits));
  }
  return (arch_s32)val;
}

void
id_init(IDStage *stage)
{
  arch_zero(stage, sizeof(*stage));
}

arch_s32
id_decode_imm(arch_u32 instr)
{
  arch_u32 opcode = instr & 0x7Fu;
  switch (opcode) {
    case RV_OPC_OP_IMM:
    case RV_OPC_LOAD:
    case RV_OPC_JALR: {
      /* I-type: imm[11:0] = instr[31:20] */
      arch_u32 imm = (instr >> 20) & 0xFFFu;
      return sign_extend(imm, 12);
    }
    case RV_OPC_STORE: {
      /* S-type: imm[11:5] = instr[31:25], imm[4:0] = instr[11:7] */
      arch_u32 imm = (((instr >> 25) & 0x7Fu) << 5) | ((instr >> 7) & 0x1Fu);
      return sign_extend(imm, 12);
    }
    case RV_OPC_BRANCH: {
      /* B-type: imm[12|10:5|4:1|11] */
      arch_u32 imm = (((instr >> 31) & 0x1u) << 12) |
                     (((instr >> 7) & 0x1u) << 11) |
                     (((instr >> 25) & 0x3Fu) << 5) |
                     (((instr >> 8) & 0xFu) << 1);
      return sign_extend(imm, 13);
    }
    case RV_OPC_LUI:
    case RV_OPC_AUIPC: {
      /* U-type: imm[31:12] = instr[31:12], lower 12 bits zero */
      return (arch_s32)(instr & 0xFFFFF000u);
    }
    case RV_OPC_JAL: {
      /* J-type: imm[20|10:1|11|19:12] */
      arch_u32 imm = (((instr >> 31) & 0x1u) << 20) |
                     (((instr >> 12) & 0xFFu) << 12) |
                     (((instr >> 20) & 0x1u) << 11) |
                     (((instr >> 21) & 0x3FFu) << 1);
      return sign_extend(imm, 21);
    }
    default:
      return 0;
  }
}

void
id_decode_control(arch_u32 instr,
                  arch_u8 *rs1_out,
                  arch_u8 *rs2_out,
                  arch_u8 *rd_out,
                  arch_s32 *imm_out,
                  ControlSignals *ctrl)
{
  arch_zero(ctrl, sizeof(*ctrl));

  arch_u32 opcode = instr & 0x7Fu;
  arch_u8 rd  = (arch_u8)((instr >> 7) & 0x1Fu);
  arch_u8 f3  = (arch_u8)((instr >> 12) & 0x07u);
  arch_u8 rs1 = (arch_u8)((instr >> 15) & 0x1Fu);
  arch_u8 rs2 = (arch_u8)((instr >> 20) & 0x1Fu);
  arch_u8 f7  = (arch_u8)((instr >> 25) & 0x7Fu);

  *rs1_out = 0;
  *rs2_out = 0;
  *rd_out  = 0;
  *imm_out = id_decode_imm(instr);

  switch (opcode) {
    case RV_OPC_OP: /* R-type ALU */
      *rs1_out = rs1;
      *rs2_out = rs2;
      *rd_out  = rd;
      ctrl->reg_write = 1;
      ctrl->alu_src   = 0;
      switch (f3) {
        case 0x0: ctrl->alu_op = (f7 == 0x20) ? ALU_OP_SUB : ALU_OP_ADD; break;
        case 0x1: ctrl->alu_op = ALU_OP_SLL; break;
        case 0x2: ctrl->alu_op = ALU_OP_SLT; break;
        case 0x3: ctrl->alu_op = ALU_OP_SLTU; break;
        case 0x4: ctrl->alu_op = ALU_OP_XOR; break;
        case 0x5: ctrl->alu_op = (f7 == 0x20) ? ALU_OP_SRA : ALU_OP_SRL; break;
        case 0x6: ctrl->alu_op = ALU_OP_OR; break;
        case 0x7: ctrl->alu_op = ALU_OP_AND; break;
        default:  ctrl->illegal = 1; break;
      }
      break;

    case RV_OPC_OP_IMM: /* I-type ALU */
      *rs1_out = rs1;
      *rd_out  = rd;
      ctrl->reg_write = 1;
      ctrl->alu_src   = 1;
      switch (f3) {
        case 0x0: ctrl->alu_op = ALU_OP_ADD; break;
        case 0x1: ctrl->alu_op = ALU_OP_SLL; *imm_out = (arch_s32)(rs2 & 0x1Fu); break;
        case 0x2: ctrl->alu_op = ALU_OP_SLT; break;
        case 0x3: ctrl->alu_op = ALU_OP_SLTU; break;
        case 0x4: ctrl->alu_op = ALU_OP_XOR; break;
        case 0x5:
          ctrl->alu_op = (f7 == 0x20) ? ALU_OP_SRA : ALU_OP_SRL;
          *imm_out = (arch_s32)(rs2 & 0x1Fu);
          break;
        case 0x6: ctrl->alu_op = ALU_OP_OR; break;
        case 0x7: ctrl->alu_op = ALU_OP_AND; break;
        default:  ctrl->illegal = 1; break;
      }
      break;

    case RV_OPC_LOAD:
      *rs1_out = rs1;
      *rd_out  = rd;
      ctrl->reg_write  = 1;
      ctrl->mem_read   = 1;
      ctrl->mem_to_reg = 1;
      ctrl->alu_src    = 1;
      ctrl->alu_op     = ALU_OP_ADD;
      switch (f3) {
        case 0x0: ctrl->mem_size = MEM_SIZE_BYTE; ctrl->mem_unsigned = 0; break;
        case 0x1: ctrl->mem_size = MEM_SIZE_HALF; ctrl->mem_unsigned = 0; break;
        case 0x2: ctrl->mem_size = MEM_SIZE_WORD; ctrl->mem_unsigned = 0; break;
        case 0x4: ctrl->mem_size = MEM_SIZE_BYTE; ctrl->mem_unsigned = 1; break;
        case 0x5: ctrl->mem_size = MEM_SIZE_HALF; ctrl->mem_unsigned = 1; break;
        default:  ctrl->illegal = 1; break;
      }
      break;

    case RV_OPC_STORE:
      *rs1_out = rs1;
      *rs2_out = rs2;
      ctrl->mem_write = 1;
      ctrl->alu_src   = 1;
      ctrl->alu_op    = ALU_OP_ADD;
      switch (f3) {
        case 0x0: ctrl->mem_size = MEM_SIZE_BYTE; break;
        case 0x1: ctrl->mem_size = MEM_SIZE_HALF; break;
        case 0x2: ctrl->mem_size = MEM_SIZE_WORD; break;
        default:  ctrl->illegal = 1; break;
      }
      break;

    case RV_OPC_BRANCH:
      *rs1_out = rs1;
      *rs2_out = rs2;
      ctrl->branch = 1;
      ctrl->alu_op = ALU_OP_SUB;
      switch (f3) {
        case 0x0: ctrl->br_cond = BR_EQ; break;
        case 0x1: ctrl->br_cond = BR_NE; break;
        case 0x4: ctrl->br_cond = BR_LT; break;
        case 0x5: ctrl->br_cond = BR_GE; break;
        case 0x6: ctrl->br_cond = BR_LTU; break;
        case 0x7: ctrl->br_cond = BR_GEU; break;
        default:  ctrl->illegal = 1; break;
      }
      break;

    case RV_OPC_LUI:
      *rd_out = rd;
      ctrl->reg_write = 1;
      ctrl->alu_src   = 1;
      ctrl->lui       = 1;
      ctrl->alu_op    = ALU_OP_PASS_B;
      break;

    case RV_OPC_AUIPC:
      *rd_out = rd;
      ctrl->reg_write = 1;
      ctrl->alu_src   = 1;
      ctrl->auipc     = 1;
      ctrl->alu_op    = ALU_OP_ADD;
      break;

    case RV_OPC_JAL:
      *rd_out = rd;
      ctrl->reg_write = 1;
      ctrl->jump      = 1;
      ctrl->alu_op    = ALU_OP_ADD;
      break;

    case RV_OPC_JALR:
      *rs1_out = rs1;
      *rd_out  = rd;
      ctrl->reg_write = 1;
      ctrl->jump      = 1;
      ctrl->jalr      = 1;
      ctrl->alu_src   = 1;
      ctrl->alu_op    = ALU_OP_ADD;
      break;

    case RV_OPC_SYSTEM:
      /* ECALL (0x00000073) and EBREAK (0x00100073) halt cleanly */
      ctrl->halt = 1;
      ctrl->alu_op = ALU_OP_NOP;
      break;

    default:
      ctrl->illegal = 1;
      ctrl->alu_op = ALU_OP_NOP;
      break;
  }
}

const char *
id_instr_mnemonic(arch_u32 instr)
{
  if (instr == ARCH_NOP_INSTR) return "NOP";
  arch_u32 opcode = instr & 0x7Fu;
  arch_u8 f3 = (arch_u8)((instr >> 12) & 0x07u);
  arch_u8 f7 = (arch_u8)((instr >> 25) & 0x7Fu);

  switch (opcode) {
    case RV_OPC_OP:
      switch (f3) {
        case 0: return (f7 == 0x20) ? "SUB" : "ADD";
        case 1: return "SLL";
        case 2: return "SLT";
        case 3: return "SLTU";
        case 4: return "XOR";
        case 5: return (f7 == 0x20) ? "SRA" : "SRL";
        case 6: return "OR";
        case 7: return "AND";
      }
      break;
    case RV_OPC_OP_IMM:
      switch (f3) {
        case 0: return "ADDI";
        case 1: return "SLLI";
        case 2: return "SLTI";
        case 3: return "SLTIU";
        case 4: return "XORI";
        case 5: return (f7 == 0x20) ? "SRAI" : "SRLI";
        case 6: return "ORI";
        case 7: return "ANDI";
      }
      break;
    case RV_OPC_LOAD:
      switch (f3) {
        case 0: return "LB";
        case 1: return "LH";
        case 2: return "LW";
        case 4: return "LBU";
        case 5: return "LHU";
      }
      break;
    case RV_OPC_STORE:
      switch (f3) {
        case 0: return "SB";
        case 1: return "SH";
        case 2: return "SW";
      }
      break;
    case RV_OPC_BRANCH:
      switch (f3) {
        case 0: return "BEQ";
        case 1: return "BNE";
        case 4: return "BLT";
        case 5: return "BGE";
        case 6: return "BLTU";
        case 7: return "BGEU";
      }
      break;
    case RV_OPC_LUI:    return "LUI";
    case RV_OPC_AUIPC:  return "AUIPC";
    case RV_OPC_JAL:    return "JAL";
    case RV_OPC_JALR:   return "JALR";
    case RV_OPC_SYSTEM: return ((instr >> 20) & 0x1u) ? "EBREAK" : "ECALL";
    default:            break;
  }
  return "ILLEGAL";
}

void
id_step(IDStage *stage,
        RegFile *rf,
        const IF_ID_Reg *if_id_in,
        ID_EX_Reg *id_ex_out,
        arch_u8 stall,
        arch_u8 flush)
{
  if (stall) {
    return;
  }

  if (flush || !if_id_in->valid) {
    arch_zero(id_ex_out, sizeof(*id_ex_out));
    id_ex_out->instr = ARCH_NOP_INSTR;
    return;
  }

  arch_u8 rs1 = 0, rs2 = 0, rd = 0;
  arch_s32 imm = 0;
  ControlSignals ctrl;
  id_decode_control(if_id_in->instr, &rs1, &rs2, &rd, &imm, &ctrl);

  if (ctrl.illegal) {
    stage->illegal_count++;
  } else {
    stage->decoded_count++;
  }

  id_ex_out->valid       = 1;
  id_ex_out->pc          = if_id_in->pc;
  id_ex_out->pc_plus4    = if_id_in->pc_plus4;
  id_ex_out->instr       = if_id_in->instr;
  id_ex_out->rs1         = rs1;
  id_ex_out->rs2         = rs2;
  id_ex_out->rd          = rd;
  id_ex_out->rs1_val     = regfile_read(rf, rs1);
  id_ex_out->rs2_val     = regfile_read(rf, rs2);
  id_ex_out->imm         = imm;
  id_ex_out->pred_taken  = if_id_in->pred_taken;
  id_ex_out->pred_target = if_id_in->pred_target;
  id_ex_out->ctrl        = ctrl;
}
