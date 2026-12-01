#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"
#include "arch/arch_tests.h"

int
main(int argc, char *argv[])
{
  int failures = arch_run_all_tests();
  exit(failures == 0 ? 0 : 1);
}
