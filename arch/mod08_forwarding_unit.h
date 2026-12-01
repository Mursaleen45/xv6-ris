#ifndef ARCH_MOD08_FORWARDING_UNIT_H
#define ARCH_MOD08_FORWARDING_UNIT_H

#include "arch/arch_types.h"

/*
 * Module 8: Data Forwarding (Bypassing) Unit
 * - Resolves EX-to-EX and MEM-to-EX Read-After-Write (RAW) data hazards
 * - Enforces EX/MEM priority over MEM/WB when both target the same register
 * - Protects x0 from spurious forwarding
 */

void forwarding_init(ForwardingUnit *fu);
void forwarding_resolve(ForwardingUnit *fu,
                        const ID_EX_Reg *id_ex,
                        const EX_MEM_Reg *ex_mem,
                        const MEM_WB_Reg *mem_wb);

#endif /* ARCH_MOD08_FORWARDING_UNIT_H */
