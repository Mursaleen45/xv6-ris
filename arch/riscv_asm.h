#ifndef ARCH_RISCV_ASM_H
#define ARCH_RISCV_ASM_H

#include "arch/arch_types.h"

/*
 * Mini RV32I Machine Code Encoder Macros
 * Allows writing clean RISC-V programs directly in C for demos and testbenches.
 */

/* Opcodes */
#define RV_OPC_LUI    0x37u
#define RV_OPC_AUIPC  0x17u
#define RV_OPC_JAL    0x6Fu
#define RV_OPC_JALR   0x67u
#define RV_OPC_BRANCH 0x63u
#define RV_OPC_LOAD   0x03u
#define RV_OPC_STORE  0x23u
#define RV_OPC_OP_IMM 0x13u
#define RV_OPC_OP     0x33u
#define RV_OPC_SYSTEM 0x73u

/* Generic Format Encoders */
#define RV_R_TYPE(f7, rs2, rs1, f3, rd, opc) \
  ((((arch_u32)(f7) & 0x7Fu) << 25) | (((arch_u32)(rs2) & 0x1Fu) << 20) | \
   (((arch_u32)(rs1) & 0x1Fu) << 15) | (((arch_u32)(f3) & 0x07u) << 12) | \
   (((arch_u32)(rd) & 0x1Fu) << 7) | ((arch_u32)(opc) & 0x7Fu))

#define RV_I_TYPE(imm, rs1, f3, rd, opc) \
  ((((arch_u32)(imm) & 0xFFFu) << 20) | (((arch_u32)(rs1) & 0x1Fu) << 15) | \
   (((arch_u32)(f3) & 0x07u) << 12) | (((arch_u32)(rd) & 0x1Fu) << 7) | \
   ((arch_u32)(opc) & 0x7Fu))

#define RV_S_TYPE(imm, rs2, rs1, f3, opc) \
  (((((arch_u32)(imm) >> 5) & 0x7Fu) << 25) | (((arch_u32)(rs2) & 0x1Fu) << 20) | \
   (((arch_u32)(rs1) & 0x1Fu) << 15) | (((arch_u32)(f3) & 0x07u) << 12) | \
   (((arch_u32)(imm) & 0x1Fu) << 7) | ((arch_u32)(opc) & 0x7Fu))

#define RV_B_TYPE(imm, rs2, rs1, f3, opc) \
  (((((arch_u32)(imm) >> 12) & 0x1u) << 31) | \
   ((((arch_u32)(imm) >> 5) & 0x3Fu) << 25) | \
   (((arch_u32)(rs2) & 0x1Fu) << 20) | (((arch_u32)(rs1) & 0x1Fu) << 15) | \
   (((arch_u32)(f3) & 0x07u) << 12) | ((((arch_u32)(imm) >> 1) & 0xFu) << 8) | \
   ((((arch_u32)(imm) >> 11) & 0x1u) << 7) | ((arch_u32)(opc) & 0x7Fu))

#define RV_U_TYPE(imm, rd, opc) \
  (((arch_u32)(imm) & 0xFFFFF000u) | (((arch_u32)(rd) & 0x1Fu) << 7) | \
   ((arch_u32)(opc) & 0x7Fu))

#define RV_J_TYPE(imm, rd, opc) \
  (((((arch_u32)(imm) >> 20) & 0x1u) << 31) | \
   ((((arch_u32)(imm) >> 1) & 0x3FFu) << 21) | \
   ((((arch_u32)(imm) >> 11) & 0x1u) << 20) | \
   ((((arch_u32)(imm) >> 12) & 0xFFu) << 12) | \
   (((arch_u32)(rd) & 0x1Fu) << 7) | ((arch_u32)(opc) & 0x7Fu))

/* R-type ALU instructions */
#define RV_ADD(rd, rs1, rs2)  RV_R_TYPE(0x00, rs2, rs1, 0x0, rd, RV_OPC_OP)
#define RV_SUB(rd, rs1, rs2)  RV_R_TYPE(0x20, rs2, rs1, 0x0, rd, RV_OPC_OP)
#define RV_SLL(rd, rs1, rs2)  RV_R_TYPE(0x00, rs2, rs1, 0x1, rd, RV_OPC_OP)
#define RV_SLT(rd, rs1, rs2)  RV_R_TYPE(0x00, rs2, rs1, 0x2, rd, RV_OPC_OP)
#define RV_SLTU(rd, rs1, rs2) RV_R_TYPE(0x00, rs2, rs1, 0x3, rd, RV_OPC_OP)
#define RV_XOR(rd, rs1, rs2)  RV_R_TYPE(0x00, rs2, rs1, 0x4, rd, RV_OPC_OP)
#define RV_SRL(rd, rs1, rs2)  RV_R_TYPE(0x00, rs2, rs1, 0x5, rd, RV_OPC_OP)
#define RV_SRA(rd, rs1, rs2)  RV_R_TYPE(0x20, rs2, rs1, 0x5, rd, RV_OPC_OP)
#define RV_OR(rd, rs1, rs2)   RV_R_TYPE(0x00, rs2, rs1, 0x6, rd, RV_OPC_OP)
#define RV_AND(rd, rs1, rs2)  RV_R_TYPE(0x00, rs2, rs1, 0x7, rd, RV_OPC_OP)

/* I-type ALU immediate instructions */
#define RV_ADDI(rd, rs1, imm)  RV_I_TYPE(imm, rs1, 0x0, rd, RV_OPC_OP_IMM)
#define RV_SLTI(rd, rs1, imm)  RV_I_TYPE(imm, rs1, 0x2, rd, RV_OPC_OP_IMM)
#define RV_SLTIU(rd, rs1, imm) RV_I_TYPE(imm, rs1, 0x3, rd, RV_OPC_OP_IMM)
#define RV_XORI(rd, rs1, imm)  RV_I_TYPE(imm, rs1, 0x4, rd, RV_OPC_OP_IMM)
#define RV_ORI(rd, rs1, imm)   RV_I_TYPE(imm, rs1, 0x6, rd, RV_OPC_OP_IMM)
#define RV_ANDI(rd, rs1, imm)  RV_I_TYPE(imm, rs1, 0x7, rd, RV_OPC_OP_IMM)
#define RV_SLLI(rd, rs1, sh)   RV_R_TYPE(0x00, sh, rs1, 0x1, rd, RV_OPC_OP_IMM)
#define RV_SRLI(rd, rs1, sh)   RV_R_TYPE(0x00, sh, rs1, 0x5, rd, RV_OPC_OP_IMM)
#define RV_SRAI(rd, rs1, sh)   RV_R_TYPE(0x20, sh, rs1, 0x5, rd, RV_OPC_OP_IMM)

/* Loads */
#define RV_LB(rd, rs1, imm)  RV_I_TYPE(imm, rs1, 0x0, rd, RV_OPC_LOAD)
#define RV_LH(rd, rs1, imm)  RV_I_TYPE(imm, rs1, 0x1, rd, RV_OPC_LOAD)
#define RV_LW(rd, rs1, imm)  RV_I_TYPE(imm, rs1, 0x2, rd, RV_OPC_LOAD)
#define RV_LBU(rd, rs1, imm) RV_I_TYPE(imm, rs1, 0x4, rd, RV_OPC_LOAD)
#define RV_LHU(rd, rs1, imm) RV_I_TYPE(imm, rs1, 0x5, rd, RV_OPC_LOAD)

/* Stores */
#define RV_SB(rs2, rs1, imm) RV_S_TYPE(imm, rs2, rs1, 0x0, RV_OPC_STORE)
#define RV_SH(rs2, rs1, imm) RV_S_TYPE(imm, rs2, rs1, 0x1, RV_OPC_STORE)
#define RV_SW(rs2, rs1, imm) RV_S_TYPE(imm, rs2, rs1, 0x2, RV_OPC_STORE)

/* Branches */
#define RV_BEQ(rs1, rs2, imm)  RV_B_TYPE(imm, rs2, rs1, 0x0, RV_OPC_BRANCH)
#define RV_BNE(rs1, rs2, imm)  RV_B_TYPE(imm, rs2, rs1, 0x1, RV_OPC_BRANCH)
#define RV_BLT(rs1, rs2, imm)  RV_B_TYPE(imm, rs2, rs1, 0x4, RV_OPC_BRANCH)
#define RV_BGE(rs1, rs2, imm)  RV_B_TYPE(imm, rs2, rs1, 0x5, RV_OPC_BRANCH)
#define RV_BLTU(rs1, rs2, imm) RV_B_TYPE(imm, rs2, rs1, 0x6, RV_OPC_BRANCH)
#define RV_BGEU(rs1, rs2, imm) RV_B_TYPE(imm, rs2, rs1, 0x7, RV_OPC_BRANCH)

/* Upper Immediates & Jumps */
#define RV_LUI(rd, imm)        RV_U_TYPE(imm, rd, RV_OPC_LUI)
#define RV_AUIPC(rd, imm)      RV_U_TYPE(imm, rd, RV_OPC_AUIPC)
#define RV_JAL(rd, imm)        RV_J_TYPE(imm, rd, RV_OPC_JAL)
#define RV_JALR(rd, rs1, imm)  RV_I_TYPE(imm, rs1, 0x0, rd, RV_OPC_JALR)

/* Pseudo / System */
#define RV_NOP()               RV_ADDI(0, 0, 0)
#define RV_ECALL()             0x00000073u
#define RV_EBREAK()            0x00100073u

#endif /* ARCH_RISCV_ASM_H */
