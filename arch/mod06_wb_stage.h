#ifndef ARCH_MOD06_WB_STAGE_H
#define ARCH_MOD06_WB_STAGE_H

#include "arch/arch_types.h"

/*
 * Module 6: Write Back Stage (WB)
 * - Write-Back multiplexer (ALU result / Memory Load data / PC+4 link)
 * - Commits architectural result to Module 3 (Register File)
 * - Tracks instruction retirement count (instret) and halt detection
 */

void     wb_init(WBStage *stage);
arch_u32 wb_select_value(const MEM_WB_Reg *mem_wb);
void     wb_step(WBStage *stage, RegFile *rf, const MEM_WB_Reg *mem_wb_in);

#endif /* ARCH_MOD06_WB_STAGE_H */
