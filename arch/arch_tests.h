#ifndef ARCH_TESTS_H
#define ARCH_TESTS_H

/*
 * Runs all 10 individual module testbenches plus end-to-end 5-stage pipeline
 * integration tests. Returns 0 if every test passes, or the number of failures.
 */
int arch_run_all_tests(void);

#endif /* ARCH_TESTS_H */
