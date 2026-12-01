#ifndef ARCH_MOD05_MEM_STAGE_H
#define ARCH_MOD05_MEM_STAGE_H

#include "arch/arch_types.h"

/*
 * Module 5: Memory Access Stage (MEM)
 * - Handles LB, LH, LW, LBU, LHU loads and SB, SH, SW stores
 * - Integrates with Module 10 (L1 Data Cache) & backing DMEM
 * - Supports multi-cycle cache miss stalls
 */

void    mem_init(MEMStage *stage);
arch_u8 mem_step(MEMStage *stage,
                 L1Cache *cache,
                 const EX_MEM_Reg *ex_mem_in,
                 MEM_WB_Reg *mem_wb_out);

#endif /* ARCH_MOD05_MEM_STAGE_H */
