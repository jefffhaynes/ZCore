#pragma once

#if !defined(CONFIG_HAS_NRFX)
#error "Saadc.h drives Nordic's SAADC from (D)PPI; use Adc.h on this SoC"
#endif

#include "TaskAddress.h"
#include "ErrorConverter.h"
#include "EventHandler.h"
#include "Array.h"
#include "Interconnect.h"
#include "PingPongBuffer.h"
#include <nrfx_saadc.h>

namespace ZCore
{

// IRQ_CONNECT is here because it can't be in a template: GCC before 14 drops its section attribute there without a
// warning. The handler is then missing from Zephyr's interrupt table, and the first interrupt is a fatal error.
class SaadcInterrupt
{
protected:
    static void Connect()
    {
        IRQ_CONNECT(DT_IRQN(DT_NODELABEL(adc)),
                    DT_IRQ(DT_NODELABEL(adc), priority),
                    nrfx_isr, nrfx_saadc_irq_handler, 0);
    }
};


// Samples AIN0 and the inputs after it, one for each channel.
template<uint32_t Channels>
class Saadc : SaadcInterrupt
{
    static_assert(Channels > 0 && Channels <= SAADC_CH_NUM, "The SAADC doesn't have that many channels");

public:
    static const uint32_t ChannelCount = Channels;
    static const uint32_t SampleCount = ChannelCount;

    static ReturnCode Initialize()
    {
        if (_initialized)
        {
            return ReturnCode::Success;
        }

        Connect();

        auto err = nrfx_saadc_init(DT_IRQ(DT_NODELABEL(adc), priority));
        auto rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        for (uint8_t i = 0; i < ChannelCount; i++)
        {
            nrfx_saadc_channel_t channel = NRFX_SAADC_DEFAULT_CHANNEL_SE(GetInput(i), i);
            channel.channel_config.gain = NRF_SAADC_GAIN1_3;
            channel.channel_config.acq_time = NRF_SAADC_ACQTIME_3US;

            err = nrfx_saadc_channel_config(&channel);
            rc = ErrorConverter::Convert(err);
            CHECK_RETURN_CODE(rc);
        }

        nrfx_saadc_adv_config_t config = NRFX_SAADC_DEFAULT_ADV_CONFIG;
        config.internal_timer_cc = 0;
        config.start_on_end = false;

        auto channel_mask = nrfx_saadc_channels_configured_get();
        err = nrfx_saadc_advanced_mode_set(channel_mask, Resolution, &config, OnEvent);
        rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);
                                       
        rc = SetActiveBuffer();
        CHECK_RETURN_CODE(rc);

        err = nrfx_saadc_mode_trigger();
        rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);


        _initialized = true;

        return ReturnCode::Success;
    }


    static EventAddress GetEndEventAddress()
    {
        auto addressValue = nrf_saadc_event_address_get(NRF_SAADC, NRF_SAADC_EVENT_END);
        return EventAddress(addressValue);
    }

    static EventAddress GetResultDoneEventAddress()
    {
        auto addressValue = nrf_saadc_event_address_get(NRF_SAADC, NRF_SAADC_EVENT_RESULTDONE);
        return EventAddress(addressValue);
    }

    static TaskAddress GetSampleTaskAddress()
    {
        auto addressValue = nrf_saadc_task_address_get(NRF_SAADC, NRF_SAADC_TASK_SAMPLE);
        return TaskAddress(addressValue);
    }

    static TaskAddress GetStartTaskAddress()
    {
        auto addressValue = nrf_saadc_task_address_get(NRF_SAADC, NRF_SAADC_TASK_START);
        return TaskAddress(addressValue);
    }

    static EventHandler<FixedSpan<float, ChannelCount>> Sample;

private:
    static const nrf_saadc_resolution_t Resolution = NRF_SAADC_RESOLUTION_12BIT;

    static bool _initialized;
    static PingPongBuffer<int16_t, SampleCount> _buffer;

    static constexpr auto GetInput(uint8_t channel)
    {
        // nrfx 4 numbers the inputs from 0, and nrfx 3 as the register does, from 1.
#if NRFX_RELEASE_VER_MAJOR >= 4
        return static_cast<nrfx_analog_input_t>(NRFX_ANALOG_EXTERNAL_AIN0 + channel);
#else
        return static_cast<nrf_saadc_input_t>(NRF_SAADC_INPUT_AIN0 + channel);
#endif
    }

    static float ToRatio(int16_t sample)
    {
        return static_cast<float>(sample) / nrf_saadc_value_max_get(Resolution);
    }

    static ReturnCode SetActiveBuffer()
    {
        auto buffer = _buffer.GetActive();
        auto err = nrfx_saadc_buffer_set(buffer.GetData(), buffer.GetLength());
        return ErrorConverter::Convert(err);
    }

    static void OnEvent(nrfx_saadc_evt_t const * p_event)
    {
        switch (p_event->type)
        {
            case NRFX_SAADC_EVT_READY:
                break;                        
                
            case NRFX_SAADC_EVT_BUF_REQ:
                {
                    _buffer.Swap();
                    // The driver takes no result.
                    (void) SetActiveBuffer();
                    break;
                }

            case NRFX_SAADC_EVT_DONE:
            {
                Span<const int16_t> samples(static_cast<const int16_t*>(p_event->data.done.p_buffer),
                    p_event->data.done.size);

                Array<float, ChannelCount> channels;
                (void) samples.CopyTo(channels.AsSpan(), ToRatio);

                (void) Sample.Invoke(channels.AsFixedSpan());
            }
            default:
                break;
        }
    }

    constexpr Saadc() = default;
};

template<uint32_t Channels>
inline bool Saadc<Channels>::_initialized = false;

template<uint32_t Channels>
inline PingPongBuffer<int16_t, Saadc<Channels>::SampleCount> Saadc<Channels>::_buffer;

template<uint32_t Channels>
inline EventHandler<FixedSpan<float, Saadc<Channels>::ChannelCount>> Saadc<Channels>::Sample;

}
