#pragma once

#include "Aligned.h"

namespace ZCore
{

static_assert(alignof(Aligned<int, 16>) == 16);

}
