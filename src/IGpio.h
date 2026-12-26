#pragma once

#include "ReturnCode.h"

class IGpio
{
public:
    virtual constexpr ~IGpio() = default;

    virtual ReturnCode Set(bool value) = 0;
};
