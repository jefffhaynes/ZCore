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


// #pragma GCC push_options
// #pragma GCC optimize ("O0")


// TODO template for different channel counts. IRQ_CONNECT has to stay out of the template: before GCC 14 the interrupt
// it connects there is never handled.
class Saadc
{
public:
    static const uint32_t ChannelCount = 4;
    static const uint32_t SampleCount = ChannelCount;

    static ReturnCode Initialize()
    {
        if (_initialized)
        {
            return ReturnCode::Success;
        }

        IRQ_CONNECT(DT_IRQN(DT_NODELABEL(adc)),
                    DT_IRQ(DT_NODELABEL(adc), priority),
                    nrfx_isr, nrfx_saadc_irq_handler, 0);
        
        auto err = nrfx_saadc_init(DT_IRQ(DT_NODELABEL(adc), priority));
        auto rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        nrfx_saadc_channel_t channels[ChannelCount] = 
        {
#if NRFX_RELEASE_VER_MAJOR >= 4
            // Its macro casts, so the register's values below would pass too, each for the next input up.
            NRFX_SAADC_DEFAULT_CHANNEL_SE(NRFX_ANALOG_EXTERNAL_AIN0, 0),
            NRFX_SAADC_DEFAULT_CHANNEL_SE(NRFX_ANALOG_EXTERNAL_AIN1, 1),
            NRFX_SAADC_DEFAULT_CHANNEL_SE(NRFX_ANALOG_EXTERNAL_AIN2, 2),
            NRFX_SAADC_DEFAULT_CHANNEL_SE(NRFX_ANALOG_EXTERNAL_AIN3, 3),
#else
            NRFX_SAADC_DEFAULT_CHANNEL_SE(NRF_SAADC_INPUT_AIN0, 0),
            NRFX_SAADC_DEFAULT_CHANNEL_SE(NRF_SAADC_INPUT_AIN1, 1),
            NRFX_SAADC_DEFAULT_CHANNEL_SE(NRF_SAADC_INPUT_AIN2, 2),
            NRFX_SAADC_DEFAULT_CHANNEL_SE(NRF_SAADC_INPUT_AIN3, 3),
#endif
        };

        for (uint32_t i = 0; i < ChannelCount; i++)
        {
            channels[i].channel_config.gain = NRF_SAADC_GAIN1_3;
            channels[i].channel_config.acq_time = NRF_SAADC_ACQTIME_3US;
        }

        err = nrfx_saadc_channels_config(channels, ChannelCount);
        rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);
        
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

inline bool Saadc::_initialized = false;
inline PingPongBuffer<int16_t, Saadc::SampleCount> Saadc::_buffer;
inline EventHandler<FixedSpan<float, Saadc::ChannelCount>> Saadc::Sample;


// #pragma GCC pop_options
