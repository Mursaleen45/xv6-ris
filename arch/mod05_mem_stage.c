#include "arch/mod05_mem_stage.h"
#include "arch/mod10_cache.h"

void
mem_init(MEMStage *stage)
{
  arch_zero(stage, sizeof(*stage));
}

/*
 * Executes one cycle of the MEM stage.
 * Returns 1 if the pipeline must stall due to a multi-cycle L1 cache miss,
 * or 0 if the memory access completed this cycle and populated mem_wb_out.
 */
arch_u8
mem_step(MEMStage *stage,
         L1Cache *cache,
         const EX_MEM_Reg *ex_mem_in,
         MEM_WB_Reg *mem_wb_out)
{
  /* Continue servicing an in-flight cache miss without re-accessing cache */
  if (stage->miss_active) {
    if (stage->pending_stall_cycles > 1) {
      stage->pending_stall_cycles--;
      arch_zero(mem_wb_out, sizeof(*mem_wb_out));
      mem_wb_out->instr = ARCH_NOP_INSTR;
      return 1;
    }
    /* Final stall cycle: emit the completed memory operation into MEM/WB */
    stage->pending_stall_cycles = 0;
    stage->miss_active = 0;
    mem_wb_out->valid      = ex_mem_in->valid;
    mem_wb_out->pc         = ex_mem_in->pc;
    mem_wb_out->pc_plus4   = ex_mem_in->pc_plus4;
    mem_wb_out->instr      = ex_mem_in->instr;
    mem_wb_out->rd         = ex_mem_in->rd;
    mem_wb_out->alu_result = ex_mem_in->alu_result;
    mem_wb_out->mem_data   = stage->pending_load_val;
    mem_wb_out->ctrl       = ex_mem_in->ctrl;
    return 0;
  }

  if (!ex_mem_in->valid) {
    arch_zero(mem_wb_out, sizeof(*mem_wb_out));
    mem_wb_out->instr = ARCH_NOP_INSTR;
    return 0;
  }

  arch_u32 load_val = 0;
  arch_u32 addr = ex_mem_in->alu_result;
  arch_u32 latency = 1;

  if (ex_mem_in->ctrl.mem_read) {
    arch_u32 size = (arch_u32)ex_mem_in->ctrl.mem_size;
    if (size == 0 || addr + size > ARCH_DMEM_BYTES) {
      stage->fault_count++;
    } else {
      arch_u32 raw = 0;
      if (cache_read(cache, addr, size, &raw, &latency) != 0) {
        stage->fault_count++;
      } else {
        if (size == MEM_SIZE_BYTE) {
          load_val = ex_mem_in->ctrl.mem_unsigned
                         ? (raw & 0xFFu)
                         : (arch_u32)(arch_s32)(arch_s8)(raw & 0xFFu);
        } else if (size == MEM_SIZE_HALF) {
          load_val = ex_mem_in->ctrl.mem_unsigned
                         ? (raw & 0xFFFFu)
                         : (arch_u32)(arch_s32)(arch_s16)(raw & 0xFFFFu);
        } else {
          load_val = raw;
        }
        stage->load_count++;
        stage->bytes_read += size;
      }
    }
  } else if (ex_mem_in->ctrl.mem_write) {
    arch_u32 size = (arch_u32)ex_mem_in->ctrl.mem_size;
    if (size == 0 || addr + size > ARCH_DMEM_BYTES) {
      stage->fault_count++;
    } else {
      if (cache_write(cache, addr, size, ex_mem_in->store_val, &latency) != 0) {
        stage->fault_count++;
      } else {
        stage->store_count++;
        stage->bytes_written += size;
      }
    }
  }

  /* If cache incurred a multi-cycle miss penalty, stall pipeline */
  if (latency > 1) {
    stage->miss_active = 1;
    stage->pending_stall_cycles = latency - 1;
    stage->pending_load_val = load_val;
    arch_zero(mem_wb_out, sizeof(*mem_wb_out));
    mem_wb_out->instr = ARCH_NOP_INSTR;
    return 1;
  }

  mem_wb_out->valid      = 1;
  mem_wb_out->pc         = ex_mem_in->pc;
  mem_wb_out->pc_plus4   = ex_mem_in->pc_plus4;
  mem_wb_out->instr      = ex_mem_in->instr;
  mem_wb_out->rd         = ex_mem_in->rd;
  mem_wb_out->alu_result = ex_mem_in->alu_result;
  mem_wb_out->mem_data   = load_val;
  mem_wb_out->ctrl       = ex_mem_in->ctrl;

  return 0;
}
