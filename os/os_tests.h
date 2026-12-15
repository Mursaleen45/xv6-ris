#ifndef OS_TESTS_H
#define OS_TESTS_H

/*
 * Runs unit testbenches for all 10 Operating System modules plus an integrated
 * end-to-end mini-OS verification test. Works both natively on host GCC
 * (-DOS_HOST_TEST) and inside xv6-riscv userland (ostest).
 * Returns the number of failed checks (0 = all passed).
 */
int os_run_all_tests(void);

#endif /* OS_TESTS_H */
