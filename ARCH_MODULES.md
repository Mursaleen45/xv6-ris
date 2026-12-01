# 10-Module 32-bit Pipelined RISC-V Architecture in `xv6-ris`

This project extends **`xv6-ris`** (`xv6-riscv`) with a complete, cycle-accurate **10-module 32-bit Pipelined RISC-V (RV32I) Processor** architecture subsystem, a new xv6 kernel system call (`archinfo`), three interactive xv6 shell commands (`cpuinfo`, `archsim`, `archtest`), and automated unit + integration testbenches that run both natively on the host and inside real QEMU RISC-V.

## Pipeline Architecture Overview

```
                 +--------------------------------------------+
                 |    Module 9: Branch Predictor + BTB        |
                 +---------------------+----------------------+
                                       | pred_taken / pred_target
                                       v
+-------------+    +-------------+    +-------------+    +-------------+    +-------------+
|  Module 1   |--->|  Module 2   |--->|  Module 4   |--->|  Module 5   |--->|  Module 6   |
|  IF Stage   |    |  ID Stage   |    | EX & ALU    |    |  MEM Stage  |    |  WB Stage   |
+-------------+    +------+------+    +------+------+    +------+------+    +------+------+
       ^                  |                  ^                  |                  |
       |                  v                  |                  v                  |
       |           +-------------+           |           +-------------+           |
       |           |  Module 3   |<----------+-----------|             |<----------+
       |           |  RegFile    |   WB-to-ID Bypass     |  Module 10  |
       |           +-------------+           |           | L1 Data     |
       |                                     |           | Cache (LRU) |
       |           +-------------+    +------+------+    +-------------+
       +-----------|  Module 7   |    |  Module 8   |
     stall/flush   | Hazard Unit |    | Forwarding  |
                   +-------------+    +-------------+
```

## The 10 Implemented Modules

| # | Module | Files | Key Features |
|---|--------|-------|--------------|
| 01 | **Instruction Fetch (IF)** | `arch/mod01_if_stage.[ch]` | 32-bit PC, IMEM, Next-PC Mux (PC+4 / BP target / EX redirect / Stall), IF/ID latch with bubble flush |
| 02 | **Instruction Decode (ID)** | `arch/mod02_id_stage.[ch]` | Full RV32I decoder (R/I/S/B/U/J/SYSTEM), sign-extending ImmGen, Control Unit, mnemonic disassembler |
| 03 | **Register File (RegFile)** | `arch/mod03_regfile.[ch]` | 32×32-bit registers (`x0`–`x31`), ABI names, hardwired `x0 == 0`, dual read + single write, same-cycle WB-to-ID bypass |
| 04 | **Execute & 32-bit ALU (EX)** | `arch/mod04_ex_stage.[ch]` | 12 ALU ops (`ADD..PASS_B`), flags (Z/N/C/V), all 6 RV32I branch comparators, forwarding muxes, misprediction detector |
| 05 | **Memory Access (MEM)** | `arch/mod05_mem_stage.[ch]` | `LB/LH/LW/LBU/LHU` & `SB/SH/SW` with sign/zero extension, bounds fault checks, multi-cycle L1 cache stall handoff |
| 06 | **Write Back (WB)** | `arch/mod06_wb_stage.[ch]` | Write-back mux (ALU / Load Data / `PC+4`), RegFile commit, `instret` retirement counter, `EBREAK`/`ECALL` halt |
| 07 | **Hazard Detection Unit** | `arch/mod07_hazard_unit.[ch]` | Load-Use hazard stall + bubble insertion, Control hazard flush on branch misprediction, top-priority Cache Miss freeze |
| 08 | **Data Forwarding Unit** | `arch/mod08_forwarding_unit.[ch]` | EX-to-EX (`FWD_FROM_EX_MEM`) & MEM-to-EX (`FWD_FROM_MEM_WB`) bypassing with EX/MEM priority and `x0` protection |
| 09 | **Branch Predictor + BTB** | `arch/mod09_branch_predictor.[ch]` | Static Not-Taken, 1-Bit Dynamic, and 2-Bit Saturating Bimodal PHT (64 entries) + 64-entry Tag-checked BTB |
| 10 | **L1 Data Cache Controller** | `arch/mod10_cache.[ch]` | Configurable Direct-Mapped / N-Way Set-Associative, True LRU replacement, Write-Back (dirty eviction) & Write-Through |

## xv6 Kernel & Userland Integration

- **New System Call**: `SYS_archinfo (24)` (`kernel/archinfo.h`, `kernel/sysproc.c`, `kernel/kalloc.c`, `kernel/proc.c`) exposes live RISC-V hart ID, CPU count, timer ticks, active processes, free physical pages, RAM size, and installed module count.
- **New xv6 Shell Commands**:
  - `cpuinfo` — Displays real xv6 RISC-V kernel/hardware architecture info + the 10-module inventory.
  - `archsim <fib | hazard | branch | cache | trace | all>` — Runs built-in RV32I benchmarks and a cycle-by-cycle pipeline trace right inside xv6.
  - `archtest` — Runs the complete 10-module unit + integration testbench suite inside xv6.

## How to Build & Run Tests (in WSL / Linux)

```bash
# 1. Run the native host C testbench for all 10 modules + pipeline integration
make arch-test

# 2. Build xv6-riscv kernel and filesystem image (includes cpuinfo, archsim, archtest)
make fs.img kernel/kernel

# 3. Run automated end-to-end verification inside QEMU RISC-V
python3 test-arch.py

# 4. Boot xv6 interactively in QEMU
make qemu
# Inside xv6 shell:
$ cpuinfo
$ archtest
$ archsim trace
$ archsim all
```
