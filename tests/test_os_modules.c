#include "os/os_tests.h"

int
main(void)
{
  int failures = os_run_all_tests();
  return (failures == 0) ? 0 : 1;
}
