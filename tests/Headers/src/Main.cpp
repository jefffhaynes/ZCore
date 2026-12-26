#include <zephyr/ztest.h>

ZTEST_SUITE(headers, nullptr, nullptr, nullptr, nullptr, nullptr);

// Building this is the test: CMakeLists.txt compiles every header on its own.
ZTEST(headers, test_every_header_compiles)
{
}
