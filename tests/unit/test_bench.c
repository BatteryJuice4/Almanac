/* test_bench.c — os/bench.c gives the same checksums everywhere (the PC and the board
 * run the same work, so the simulator's device profiles compare like with like). */
#include <stdio.h>

#include "os/bench.h"
#include "test.h"

int main(void)
{
    CHECK_EQ(bench_int(10), 1186973311u);
    CHECK_EQ(bench_int(10), bench_int(10)); /* it starts from the same seed each time */
    CHECK(bench_float(100) == bench_float(100));
    TEST_MAIN_END();
}
