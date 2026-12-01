#ifndef ARCH_MOD01_IF_STAGE_H
#define ARCH_MOD01_IF_STAGE_H

#include "arch/arch_types.h"

/*
 * Module 1: Instruction Fetch (IF) Stage
 * - 32-bit Program Counter (PC)
 * - Instruction Memory (IMEM) storage & word-aligned fetch
 * - Next-PC multiplexer (PC+4 / Branch Predictor target / EX redirect / Stall hold)
 * - IF/ID pipeline latch with stall and flush (NOP bubble) support
 */

void     if_init(IFStage *stage);
int      if_load_program(IFStage *stage, const arch_u32 *words, arch_u32 count);
arch_u32 if_fetch_word(const IFStage *stage, arch_u32 pc);
void     if_set_pc(IFStage *stage, arch_u32 new_pc);
void     if_step(IFStage *stage,
                 const BranchPredictor *bp,
                 IF_ID_Reg *if_id_out,
                 arch_u8 stall,
                 arch_u8 flush,
                 arch_u8 redirect_en,
                 arch_u32 redirect_pc);

#endif /* ARCH_MOD01_IF_STAGE_H */
