#include "arch/mod08_forwarding_unit.h"

void
forwarding_init(ForwardingUnit *fu)
{
  arch_zero(fu, sizeof(*fu));
}

void
forwarding_resolve(ForwardingUnit *fu,
                   const ID_EX_Reg *id_ex,
                   const EX_MEM_Reg *ex_mem,
                   const MEM_WB_Reg *mem_wb)
{
  fu->fwd_a = FWD_NONE;
  fu->fwd_b = FWD_NONE;

  if (!id_ex->valid) {
    return;
  }

  /* Operand A (rs1) */
  if (id_ex->rs1 != 0) {
    if (ex_mem->valid && ex_mem->ctrl.reg_write && !ex_mem->ctrl.mem_read &&
        ex_mem->rd == id_ex->rs1) {
      fu->fwd_a = FWD_FROM_EX_MEM;
      fu->ex_mem_forwards++;
    } else if (mem_wb->valid && mem_wb->ctrl.reg_write && mem_wb->rd == id_ex->rs1) {
      fu->fwd_a = FWD_FROM_MEM_WB;
      fu->mem_wb_forwards++;
    }
  }

  /* Operand B (rs2) */
  if (id_ex->rs2 != 0) {
    if (ex_mem->valid && ex_mem->ctrl.reg_write && !ex_mem->ctrl.mem_read &&
        ex_mem->rd == id_ex->rs2) {
      fu->fwd_b = FWD_FROM_EX_MEM;
      fu->ex_mem_forwards++;
    } else if (mem_wb->valid && mem_wb->ctrl.reg_write && mem_wb->rd == id_ex->rs2) {
      fu->fwd_b = FWD_FROM_MEM_WB;
      fu->mem_wb_forwards++;
    }
  }
}
