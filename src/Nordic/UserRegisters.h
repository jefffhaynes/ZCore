#pragma once

#include "ErrorConverter.h"

#include <stdint.h>
#include <zephyr/device.h>
#include <zephyr/drivers/flash.h>

#if defined(CONFIG_HAS_NRFX)
#include <nrfx.h>
#endif

#if !defined(NRF_UICR_S)
#error "UserRegisters.h needs the nRF UICR OTP words (nRF53/nRF91); this SoC has no equivalent"
#endif

namespace ZCore
{

class UserRegisters
{
public:
    // For good: only erasing the whole UICR undoes it. NotSupported without CONFIG_SOC_FLASH_NRF_UICR.
    template<uint32_t Index>
    static ReturnCode Set(uint32_t value)
    {
        if(Get<Index>() == value)
        {
            return ReturnCode::Success;
        }

#if defined(CONFIG_SOC_FLASH_NRF_UICR)
        auto address = reinterpret_cast<uintptr_t>(&NRF_UICR_S->OTP[Index]);
        auto err = flash_write(DEVICE_DT_GET(DT_CHOSEN(zephyr_flash_controller)), address, &value, sizeof(value));
        auto rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        // Bits that were already 0 stay 0.
        return Get<Index>() == value ? ReturnCode::Success : ReturnCode::InvalidState;
#else
        return ReturnCode::NotSupported;
#endif
    }
    
    template<uint32_t Index>
    static constexpr uint32_t Get()
    {
        static_assert(Index < RegisterCount);

        return NRF_UICR_S->OTP[Index];
    }

private:
    static const uint32_t RegisterCount = 192;
};

}
