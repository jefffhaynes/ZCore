#include <zephyr/ztest.h>

ZTEST_SUITE(core, NULL, NULL, NULL, NULL, NULL);

// The tests in src/Testing are static_asserts, which CoreTests.cpp includes, so they've
// all passed if this builds. A test that runs gives run-native.sh a result to look for.
ZTEST(core, test_static_asserts_compiled)
{
}
