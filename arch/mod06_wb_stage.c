#include "arch/mod06_wb_stage.h"
#include "arch/mod03_regfile.h"

void
wb_init(WBStage *stage)
{
  arch_zero(stage, sizeof(*stage));
}

arch_u32
wb_select_value(const MEM_WB_Reg *mem_wb)
{
  if (!mem_wb || !mem_wb->valid) {
    return 0;
  }
  if (mem_wb->ctrl.mem_to_reg) {
    return mem_wb->mem_data;
  }
  if (mem_wb->ctrl.jump) {
    return mem_wb->pc_plus4;
  }
  return mem_wb->alu_result;
}

void
wb_step(WBStage *stage, RegFile *rf, const MEM_WB_Reg *mem_wb_in)
{
  if (!mem_wb_in->valid) {
    return;
  }

  if (mem_wb_in->ctrl.reg_write && mem_wb_in->rd != 0) {
    arch_u32 val = wb_select_value(mem_wb_in);
    regfile_write(rf, mem_wb_in->rd, val);
    stage->reg_commits++;
  }

  stage->retired_count++;

  if (mem_wb_in->ctrl.halt) {
    stage->halted = 1;
  }
}
