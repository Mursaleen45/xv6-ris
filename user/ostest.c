#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"
#include "os/os_tests.h"

int
main(int argc, char *argv[])
{
  int failures = os_run_all_tests();
  exit(failures == 0 ? 0 : 1);
}
