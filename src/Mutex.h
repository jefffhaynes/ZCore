#pragma once

#include <zephyr/kernel.h>
#include "TimeSpan.h"
#include "ErrorConverter.h"
#include "TimeHelper.h"

namespace ZCore
{

class Mutex
{
public:
    Mutex()
    {
        k_mutex_init(&_mutex);
    }

    Mutex(const Mutex&) = delete;
    Mutex& operator=(const Mutex&) = delete;
    Mutex(Mutex&&) = delete;
    Mutex& operator=(Mutex&&) = delete;

    ReturnCode Lock()
    {
        auto err = k_mutex_lock(&_mutex, TimeHelper::Forever());
        return ErrorConverter::Convert(err);
    }

    ReturnCode Lock(TimeSpan timeout)
    {
        auto err = k_mutex_lock(&_mutex, TimeHelper::ToTimeout(timeout));
        return ErrorConverter::ConvertWait(err);
    }

    ReturnCode Unlock()
    {
        auto err = k_mutex_unlock(&_mutex);
        return ErrorConverter::Convert(err);
    }

private:
    struct k_mutex _mutex;
};

}
