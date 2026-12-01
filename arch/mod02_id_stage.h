#ifndef ARCH_MOD02_ID_STAGE_H
#define ARCH_MOD02_ID_STAGE_H

#include "arch/arch_types.h"

/*
 * Module 2: Instruction Decode & Control Unit (ID) Stage
 * - Decodes all RV32I instruction formats (R, I, S, B, U, J, SYSTEM)
 * - Immediate sign-extension generator for I/S/B/U/J formats
 * - Control Unit signal generation
 * - Reads operands from Module 3 (RegFile) and latches ID/EX pipeline register
 */

void        id_init(IDStage *stage);
arch_s32    id_decode_imm(arch_u32 instr);
void        id_decode_control(arch_u32 instr,
                              arch_u8 *rs1_out,
                              arch_u8 *rs2_out,
                              arch_u8 *rd_out,
                              arch_s32 *imm_out,
                              ControlSignals *ctrl_out);
const char *id_instr_mnemonic(arch_u32 instr);
void        id_step(IDStage *stage,
                    RegFile *rf,
                    const IF_ID_Reg *if_id_in,
                    ID_EX_Reg *id_ex_out,
                    arch_u8 stall,
                    arch_u8 flush);

#endif /* ARCH_MOD02_ID_STAGE_H */
