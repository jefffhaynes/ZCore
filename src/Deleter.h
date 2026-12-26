#pragma once

#include <stdlib.h>

namespace ZCore
{

template<typename T>
class Deleter
{
public:
    Deleter(T* p) : _p(p)
    {
    }

    Deleter(const Deleter&) = delete;
    Deleter& operator=(const Deleter&) = delete;

    ~Deleter()
    {
        free(_p);
    }

private:
    T* _p;
};

}
