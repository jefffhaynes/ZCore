#pragma once

namespace ZCore
{

// When a setting's new value is written to storage: before Set returns, or within a few seconds, so that many changes
// make one write.
enum class SaveMode
{
    Immediate,
    Throttled
};

}
