#include "arch/arch_tests.h"

int
main(void)
{
  int failures = arch_run_all_tests();
  return (failures == 0) ? 0 : 1;
}
