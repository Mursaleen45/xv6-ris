#ifndef ARCH_MOD03_REGFILE_H
#define ARCH_MOD03_REGFILE_H

#include "arch/arch_types.h"

/*
 * Module 3: 32x32-bit Register File (RegFile)
 * - 32 architectural registers (x0..x31) with RISC-V ABI names
 * - Hardwired x0 == 0 protection
 * - Dual read ports (rs1, rs2) + single write port (rd)
 * - Same-cycle WB-to-ID internal write-first bypass support
 */

void        regfile_init(RegFile *rf);
arch_u32    regfile_read(RegFile *rf, arch_u8 reg_idx);
arch_u32    regfile_read_with_bypass(RegFile *rf,
                                     arch_u8 reg_idx,
                                     arch_u8 wb_we,
                                     arch_u8 wb_rd,
                                     arch_u32 wb_val);
void        regfile_write(RegFile *rf, arch_u8 reg_idx, arch_u32 value);
arch_u32    regfile_peek(const RegFile *rf, arch_u8 reg_idx);
const char *regfile_abi_name(arch_u8 reg_idx);

#endif /* ARCH_MOD03_REGFILE_H */
