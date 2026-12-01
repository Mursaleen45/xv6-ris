#ifndef ARCH_MOD07_HAZARD_UNIT_H
#define ARCH_MOD07_HAZARD_UNIT_H

#include "arch/arch_types.h"

/*
 * Module 7: Hazard Detection & Pipeline Control Unit
 * - Detects Load-Use Data Hazards (stalls IF & ID, flushes ID/EX bubble)
 * - Detects Control Hazards from EX branch misprediction or jump redirect
 * - Handles L1 Cache Miss pipeline freeze
 */

void hazard_init(HazardUnit *hu);
void hazard_detect(HazardUnit *hu,
                   const IF_ID_Reg *if_id,
                   const ID_EX_Reg *id_ex,
                   arch_u8 ex_mispredicted,
                   arch_u8 mem_cache_stall);

#endif /* ARCH_MOD07_HAZARD_UNIT_H */
