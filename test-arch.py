#!/usr/bin/env python3
"""
Automated QEMU end-to-end verification for the 10-module RISC-V architecture
project integrated into xv6-ris.
"""

import os
import select
import subprocess
import sys
import time


def wait_for(proc, needle, buf, timeout=25.0):
    deadline = time.time() + timeout
    fd = proc.stdout.fileno()
    while time.time() < deadline:
        if needle in buf:
            return buf, True
        if proc.poll() is not None:
            break
        rlist, _, _ = select.select([fd], [], [], 0.2)
        if rlist:
            chunk = os.read(fd, 4096)
            if not chunk:
                break
            text = chunk.decode("utf-8", errors="replace")
            sys.stdout.write(text)
            sys.stdout.flush()
            buf += text
    return buf, (needle in buf)


def send_cmd(proc, cmd):
    proc.stdin.write((cmd + "\n").encode("utf-8"))
    proc.stdin.flush()


def main():
    cmd = [
        "qemu-system-riscv64",
        "-machine", "virt",
        "-bios", "none",
        "-kernel", "kernel/kernel",
        "-m", "128M",
        "-smp", "1",
        "-nographic",
        "-global", "virtio-mmio.force-legacy=false",
        "-drive", "file=fs.img,if=none,format=raw,id=x0",
        "-device", "virtio-blk-device,drive=x0,bus=virtio-mmio-bus.0",
    ]

    proc = subprocess.Popen(
        cmd,
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
    )

    buf = ""
    try:
        buf, ok = wait_for(proc, "$ ", buf, timeout=20.0)
        if not ok:
            print("\n[ERROR] xv6 failed to boot to shell prompt!")
            return 1

        # 1. Verify kernel archinfo syscall via cpuinfo
        buf = ""
        send_cmd(proc, "cpuinfo")
        buf, ok = wait_for(proc, "Installed Pipelined RISC-V Modules: 10", buf, timeout=15.0)
        if not ok:
            print("\n[ERROR] cpuinfo did not report 10 modules!")
            return 1
        buf, _ = wait_for(proc, "$ ", buf, timeout=10.0)

        # 2. Run full 10-module automated testbench inside xv6
        buf = ""
        send_cmd(proc, "archtest")
        buf, ok = wait_for(proc, "Failed: 0", buf, timeout=20.0)
        if not ok:
            print("\n[ERROR] archtest reported failures inside xv6!")
            return 1
        buf, _ = wait_for(proc, "$ ", buf, timeout=10.0)

        # 3. Run all 4 pipelined simulator benchmarks inside xv6
        buf = ""
        send_cmd(proc, "archsim all")
        buf, ok = wait_for(proc, "Benchmark 4: L1 Cache Locality", buf, timeout=20.0)
        if not ok:
            print("\n[ERROR] archsim all did not finish all benchmarks!")
            return 1
        buf, _ = wait_for(proc, "$ ", buf, timeout=10.0)

        # 4. Run cycle-by-cycle pipeline trace
        buf = ""
        send_cmd(proc, "archsim trace")
        buf, ok = wait_for(proc, "Final a0 (x10) = 60", buf, timeout=15.0)
        if not ok:
            print("\n[ERROR] archsim trace did not reach Final a0 = 60!")
            return 1

        print("\n[SUCCESS] All xv6 QEMU tests (cpuinfo, archtest, archsim all, archsim trace) PASSED!")
        return 0
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=3)
        except subprocess.TimeoutExpired:
            proc.kill()


if __name__ == "__main__":
    sys.exit(main())
