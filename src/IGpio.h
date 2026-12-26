#pragma once

#include "ReturnCode.h"

namespace ZCore
{

class IGpio
{
public:
    virtual constexpr ~IGpio() = default;

    virtual ReturnCode Set(bool value) = 0;
};

}
