#include "arch/mod07_hazard_unit.h"
#include "arch/riscv_asm.h"

void
hazard_init(HazardUnit *hu)
{
  arch_zero(hu, sizeof(*hu));
}

static arch_u8
instr_uses_rs1(arch_u32 instr)
{
  arch_u32 opc = instr & 0x7Fu;
  return (opc == RV_OPC_OP || opc == RV_OPC_OP_IMM || opc == RV_OPC_LOAD ||
          opc == RV_OPC_STORE || opc == RV_OPC_BRANCH || opc == RV_OPC_JALR);
}

static arch_u8
instr_uses_rs2(arch_u32 instr)
{
  arch_u32 opc = instr & 0x7Fu;
  return (opc == RV_OPC_OP || opc == RV_OPC_STORE || opc == RV_OPC_BRANCH);
}

void
hazard_detect(HazardUnit *hu,
              const IF_ID_Reg *if_id,
              const ID_EX_Reg *id_ex,
              arch_u8 ex_mispredicted,
              arch_u8 mem_cache_stall)
{
  hu->stall_if    = 0;
  hu->stall_id    = 0;
  hu->stall_all   = 0;
  hu->flush_if_id = 0;
  hu->flush_id_ex = 0;

  /* 1. Highest priority: Structural stall from L1 cache miss in MEM stage */
  if (mem_cache_stall) {
    hu->stall_all = 1;
    hu->stall_if  = 1;
    hu->stall_id  = 1;
    hu->cache_stalls++;
    return;
  }

  /* 2. Control hazard: Branch misprediction or unpredicted jump in EX stage */
  if (ex_mispredicted) {
    hu->flush_if_id = 1;
    hu->flush_id_ex = 1;
    hu->control_flushes++;
    return;
  }

  /* 3. Load-Use Data Hazard: Load in ID/EX feeds consumer in IF/ID */
  if (id_ex->valid && id_ex->ctrl.mem_read && id_ex->rd != 0 && if_id->valid) {
    arch_u8 if_rs1 = (arch_u8)((if_id->instr >> 15) & 0x1Fu);
    arch_u8 if_rs2 = (arch_u8)((if_id->instr >> 20) & 0x1Fu);

    arch_u8 clash_rs1 = instr_uses_rs1(if_id->instr) && (if_rs1 == id_ex->rd);
    arch_u8 clash_rs2 = instr_uses_rs2(if_id->instr) && (if_rs2 == id_ex->rd);

    if (clash_rs1 || clash_rs2) {
      hu->stall_if    = 1;
      hu->stall_id    = 1;
      hu->flush_id_ex = 1;
      hu->load_use_stalls++;
    }
  }
}
