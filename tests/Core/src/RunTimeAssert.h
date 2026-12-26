#pragma once

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

// What CMakeLists.txt makes of each static_assert in src/Testing.
#define RUN_TIME_ASSERT(...)                                                    \
    static const RunTimeAssert _CONCAT(runTimeAssert, __COUNTER__)([]           \
    {                                                                           \
        return RunTimeAssert::Check(__FILE__, __LINE__, __VA_ARGS__);           \
    })

class RunTimeAssert
{
public:
    explicit RunTimeAssert(bool (*check)()) : _check(check), _next(_first)
    {
        _first = this;
    }

    RunTimeAssert(const RunTimeAssert&) = delete;
    RunTimeAssert& operator=(const RunTimeAssert&) = delete;

    static bool Check(const char* file, int line, bool condition, const char* message = "")
    {
        if (!condition)
        {
            printk("%s:%d: failed at run time: %s\n", file, line, message);
        }

        return condition;
    }

    // False if any fails, or if there are none.
    static bool CheckAll()
    {
        int count = 0;
        int failed = 0;

        for (auto assert = _first; assert != nullptr; assert = assert->_next)
        {
            count++;
            failed += assert->_check() ? 0 : 1;
        }

        printk("%d of %d static_asserts hold at run time\n", count - failed, count);

        return count > 0 && failed == 0;
    }

private:
    bool (*_check)();
    const RunTimeAssert* _next;

    inline static const RunTimeAssert* _first = nullptr;
};
