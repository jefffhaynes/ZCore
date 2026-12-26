#pragma once

#include "Pool.h"

namespace ZCore
{

static_assert([]() {
    Pool<int, 1> pool;

    {
        PoolItemHandle<int> handle;
        auto rc = pool.Acquire(handle);

        if (rc != ReturnCode::Success)
        {
            return false;
        }

        rc = pool.Acquire(handle);

        if (rc != ReturnCode::OutOfMemory)
        {
            return false;
        }
    }

    PoolItemHandle<int> handle;
    auto rc = pool.Acquire(handle);

    if (rc != ReturnCode::Success)
    {
        return false;
    }

    return true;
}());

static_assert([]() {
    Pool<int, 1> pool;

    PoolItemHandle<int> handle;
    auto rc = pool.Acquire(handle);

    if (rc != ReturnCode::Success)
    {
        return false;
    }

    handle.Get() = 1;

    PoolItemHandle<int> other;

    {
        auto shared = handle.Share();
        handle = PoolItemHandle<int>();

        if (handle.IsValid() || shared.Get() != 1 || pool.Acquire(other) != ReturnCode::OutOfMemory)
        {
            return false;
        }
    }

    return pool.Acquire(other) == ReturnCode::Success;
}(), "A shared item went back to the pool before its last handle");

static_assert(!PoolItemHandle<int>().Share().IsValid(), "Sharing an empty handle gave a valid one");

static_assert(!std::is_copy_constructible_v<Pool<int, 1>> && !std::is_copy_assignable_v<Pool<int, 1>>,
    "A copied Pool would give out the original's items");

}
