#pragma once

#include <zephyr/sys/reboot.h>

namespace ZCore
{

class System
{
public:
    // Loses throttled settings that haven't been saved yet, unless SettingsBase::FlushAll is called first.
    static void Reset()
    {
        sys_reboot(SYS_REBOOT_WARM);
    }
};

}
