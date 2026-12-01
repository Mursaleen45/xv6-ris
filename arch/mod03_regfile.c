#include "arch/mod03_regfile.h"

static const char *abi_names[ARCH_NUM_REGS] = {
  "zero", "ra", "sp",  "gp",  "tp", "t0", "t1", "t2",
  "s0",   "s1", "a0",  "a1",  "a2", "a3", "a4", "a5",
  "a6",   "a7", "s2",  "s3",  "s4", "s5", "s6", "s7",
  "s8",   "s9", "s10", "s11", "t3", "t4", "t5", "t6"
};

void
regfile_init(RegFile *rf)
{
  arch_zero(rf, sizeof(*rf));
  /* Initialize stack pointer (x2 / sp) to top of data memory */
  rf->regs[2] = ARCH_DMEM_BYTES;
}

arch_u32
regfile_read(RegFile *rf, arch_u8 reg_idx)
{
  reg_idx &= 0x1Fu;
  rf->read_count++;
  if (reg_idx == 0) {
    return 0;
  }
  return rf->regs[reg_idx];
}

arch_u32
regfile_read_with_bypass(RegFile *rf,
                         arch_u8 reg_idx,
                         arch_u8 wb_we,
                         arch_u8 wb_rd,
                         arch_u32 wb_val)
{
  reg_idx &= 0x1Fu;
  rf->read_count++;
  if (reg_idx == 0) {
    return 0;
  }
  if (wb_we && (wb_rd & 0x1Fu) == reg_idx) {
    rf->wb_bypass_count++;
    return wb_val;
  }
  return rf->regs[reg_idx];
}

void
regfile_write(RegFile *rf, arch_u8 reg_idx, arch_u32 value)
{
  reg_idx &= 0x1Fu;
  if (reg_idx == 0) {
    rf->zero_writes_ignored++;
    return;
  }
  rf->regs[reg_idx] = value;
  rf->write_count++;
}

arch_u32
regfile_peek(const RegFile *rf, arch_u8 reg_idx)
{
  reg_idx &= 0x1Fu;
  if (reg_idx == 0) {
    return 0;
  }
  return rf->regs[reg_idx];
}

const char *
regfile_abi_name(arch_u8 reg_idx)
{
  return abi_names[reg_idx & 0x1Fu];
}
