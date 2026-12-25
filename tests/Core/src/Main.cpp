#include <zephyr/ztest.h>

ZTEST_SUITE(core, NULL, NULL, NULL, NULL, NULL);

// The tests in src/Testing are static_asserts, so they've passed if this builds.
ZTEST(core, test_static_asserts_compiled)
{
}
