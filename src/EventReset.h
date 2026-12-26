#pragma once

namespace ZCore
{

// Whether a wait first clears all of an Event's flags, so that one already set doesn't end it.
enum class EventReset
{
    None,
    BeforeWait
};

}
