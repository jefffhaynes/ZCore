#pragma once

#include "IAdc.h"
#include "ErrorConverter.h"
#include "Lock.h"
#include "Range.h"

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/adc.h>

#include <cmath>

namespace ZCore
{

class Adc : public IAdc
{
public:
    Adc(const adc_dt_spec& adc) : _adc(adc)
    {
    };

    ReturnCode Initialize()
    {
        if(_initialized)
        {
            return ReturnCode::Success;
        }

        if(!device_is_ready(_adc.dev))
        {
            return ReturnCode::InvalidState;
        }

        auto err = adc_channel_setup_dt(&_adc);
        auto rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        rc = GetMax(_max);
        CHECK_RETURN_CODE(rc);

        _initialized = true;

        return ReturnCode::Success;
    }

    // OutOfRange over 32767, which 16 bits can reach. The one below takes every sample.
    ReturnCode SampleRaw(int16_t& sample) override
    {
        int32_t wide;
        auto rc = SampleRaw(wide);
        CHECK_RETURN_CODE(rc);

        if(wide > INT16_MAX)
        {
            return ReturnCode::OutOfRange;
        }

        sample = static_cast<int16_t>(wide);

        return ReturnCode::Success;
    }

    ReturnCode SampleRaw(int32_t& sample)
    {
        auto rc = Initialize();
        CHECK_RETURN_CODE(rc);

        int16_t raw = 0;

#if defined(CONFIG_NOCACHE_MEMORY)
        // Some drivers that use DMA refuse a buffer that can be cached, as one on the stack can.
        Lock lock(_bufferMutex);
        rc = Read(_buffer);
        raw = _buffer;
#else
        rc = Read(raw);
#endif
        CHECK_RETURN_CODE(rc);

        sample = IsUnsigned() ? static_cast<uint16_t>(raw) : raw;

        return ReturnCode::Success;
    }

    ReturnCode SampleVoltage(Voltage& voltage) override
    {
        int32_t mv;
        auto rc = SampleRaw(mv);
        CHECK_RETURN_CODE(rc);

        auto err = adc_raw_to_millivolts_dt(&_adc, &mv);
        rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        voltage = Voltage::FromMillivolts(mv);

        return ReturnCode::Success;
    }

    ReturnCode SampleRatio(float& value) override
    {
        Voltage voltage;
        auto rc = SampleVoltage(voltage);
        CHECK_RETURN_CODE(rc);

        value = Range<float>::ZeroToOne.Clamp(voltage / _max);

        return ReturnCode::Success;
    }

    using IAdc::Sample;

    [[deprecated("Call SampleRaw.")]]
    ReturnCode Sample(int32_t& sample)
    {
        return SampleRaw(sample);
    }

    ReturnCode GetRange(Range<Voltage>& range) override
    {
        auto rc = Initialize();
        CHECK_RETURN_CODE(rc);

        range = Range<Voltage>(Voltage::Zero(), _max);

        return ReturnCode::Success;
    }

private:
    bool _initialized = false;
    const adc_dt_spec _adc;
    Voltage _max;

#if defined(CONFIG_NOCACHE_MEMORY)
    static inline Mutex _bufferMutex;
    __nocache static inline int16_t _buffer = 0;
#endif

    // Below 16 bits, a single-ended channel can still read a little below zero, as nRF's do.
    constexpr bool IsUnsigned() const
    {
        return _adc.resolution >= 16 && !_adc.channel_cfg.differential;
    }

    ReturnCode Read(int16_t& buffer)
    {
        struct adc_sequence sequence = {
            .buffer = &buffer,
            /* buffer size in bytes, not number of samples */
            .buffer_size = sizeof(buffer)
        };

        auto err = adc_sequence_init_dt(&_adc, &sequence);
        auto rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        err = adc_read(_adc.dev, &sequence);
        return ErrorConverter::Convert(err);
    }

    ReturnCode GetMax(Voltage& max)
    {
        auto reference = (_adc.channel_cfg.reference == ADC_REF_INTERNAL) ?
            (int32_t)adc_ref_internal(_adc.dev) : _adc.vref_mv;
        
        auto err = adc_gain_invert(_adc.channel_cfg.gain, &reference);
        auto rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);
        
        max = Voltage::FromMillivolts(reference);

        return ReturnCode::Success;
    }
};

}
