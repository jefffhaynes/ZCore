#include <cmath>
#include <initializer_list>
#include <zephyr/device.h>
#include <zephyr/drivers/adc.h>
#include <zephyr/drivers/adc/adc_emul.h>
#include <zephyr/ztest.h>
#include "Adc.h"
#include "Array.h"

using namespace ZCore;

namespace
{
    const struct device* const emulator = DEVICE_DT_GET(DT_NODELABEL(adc0));

    const struct adc_dt_spec supply = ADC_DT_SPEC_GET_BY_IDX(DT_PATH(zephyr_user), 0);
    const struct adc_dt_spec internal = ADC_DT_SPEC_GET_BY_IDX(DT_PATH(zephyr_user), 1);
    const struct adc_dt_spec wide = ADC_DT_SPEC_GET_BY_IDX(DT_PATH(zephyr_user), 2);

    // For what Zephyr's emulator can't do: samples below zero, differential channels and errors.
    struct Converter
    {
        int SetupError;
        int ReadError;
        uint32_t Setups;
        uint32_t Reads;
        int16_t Sample;
    };

    Converter converter;

    int SetUpChannel(const struct device*, const struct adc_channel_cfg*)
    {
        converter.Setups++;
        return converter.SetupError;
    }

    int Read(const struct device*, const struct adc_sequence* sequence)
    {
        converter.Reads++;

        if(converter.ReadError != 0)
        {
            return converter.ReadError;
        }

        zassert_equal(sequence->buffer_size, sizeof(converter.Sample));
        *static_cast<int16_t*>(sequence->buffer) = converter.Sample;

        return 0;
    }

    DEVICE_API(adc, api) =
    {
        .channel_setup = SetUpChannel,
        .read = Read,
        .ref_internal = 1000,
    };

    DEVICE_DEFINE(converter, "converter", nullptr, nullptr, nullptr, nullptr, POST_KERNEL, CONFIG_ADC_INIT_PRIORITY,
        &api);

    struct adc_dt_spec OnConverter(uint8_t resolution, bool isDifferential)
    {
        struct adc_dt_spec spec = {};

        spec.dev = DEVICE_GET(converter);
        spec.channel_cfg_dt_node_exists = true;
        spec.channel_cfg.gain = ADC_GAIN_1;
        spec.channel_cfg.reference = ADC_REF_INTERNAL;
        spec.channel_cfg.differential = isDifferential;
        spec.resolution = resolution;

        return spec;
    }

    bool IsNear(float value, float expected, float tolerance)
    {
        return std::fabs(value - expected) <= tolerance;
    }

    void Reset(void*)
    {
        converter = {};
    }
}

ZTEST_SUITE(adc, nullptr, nullptr, Reset, nullptr, nullptr);

ZTEST(adc, test_the_range_is_from_zero_to_full_scale)
{
    Adc fromSupply(supply);
    Adc fromInternal(internal);
    Range<Voltage> range;

    zassert_equal(fromSupply.GetRange(range), ReturnCode::Success);
    zassert_true(range.Min() == Voltage::Zero());
    zassert_true(range.Max() == Voltage::FromMillivolts(1800), "%f V", (double) range.Max().ToVolts());

    zassert_equal(fromInternal.GetRange(range), ReturnCode::Success);
    zassert_true(range.Max() == Voltage::FromMillivolts(3300), "%f V", (double) range.Max().ToVolts());
}

ZTEST(adc, test_a_sample_is_the_pins_voltage)
{
    Adc adc(supply);

    for(uint32_t millivolts : { 0, 1, 225, 450, 900, 1350, 1799 })
    {
        Voltage voltage;
        float value = -1;

        zassert_equal(adc_emul_const_value_set(emulator, supply.channel_id, millivolts), 0);

        zassert_equal(adc.SampleVoltage(voltage), ReturnCode::Success);
        zassert_true(IsNear(voltage.ToVolts() * 1000, millivolts, 1.5F), "read %f V from %u mV",
            (double) voltage.ToVolts(), millivolts);

        zassert_equal(adc.SampleRatio(value), ReturnCode::Success);
        zassert_true(IsNear(value, millivolts / 1800.0F, 0.001F), "read %f of full scale from %u mV", (double) value,
            millivolts);
    }
}

ZTEST(adc, test_a_voltage_above_full_scale_reads_as_full_scale)
{
    Adc adc(supply);
    Voltage voltage;
    float value = 0;

    zassert_equal(adc_emul_const_value_set(emulator, supply.channel_id, 3000), 0);

    zassert_equal(adc.SampleVoltage(voltage), ReturnCode::Success);
    zassert_true(IsNear(voltage.ToVolts(), 1.8F, 0.0015F), "%f V", (double) voltage.ToVolts());

    zassert_equal(adc.SampleRatio(value), ReturnCode::Success);
    zassert_true(value <= 1);
    zassert_true(IsNear(value, 1, 0.001F));
}

ZTEST(adc, test_a_raw_sample_is_what_was_converted)
{
    Adc adc(internal);

    for(int16_t raw : { 0, 1, 2048, 4095 })
    {
        int16_t sample = -1;

        zassert_equal(adc_emul_const_raw_value_set(emulator, internal.channel_id, raw), 0);
        zassert_equal(adc.SampleRaw(sample), ReturnCode::Success);
        zassert_equal(sample, raw);
    }
}

ZTEST(adc, test_the_upper_half_of_16_bits_is_not_negative)
{
    Adc adc(wide);

    for(uint32_t millivolts : { 100, 1600, 1700, 3299 })
    {
        Voltage voltage;
        float value = -1;

        zassert_equal(adc_emul_const_value_set(emulator, wide.channel_id, millivolts), 0);

        zassert_equal(adc.SampleVoltage(voltage), ReturnCode::Success);
        zassert_true(IsNear(voltage.ToVolts() * 1000, millivolts, 1.5F), "read %f V from %u mV",
            (double) voltage.ToVolts(), millivolts);

        zassert_equal(adc.SampleRatio(value), ReturnCode::Success);
        zassert_true(IsNear(value, millivolts / 3300.0F, 0.001F), "read %f of full scale from %u mV", (double) value,
            millivolts);
    }
}

ZTEST(adc, test_a_raw_sample_of_16_bits_is_unsigned_unless_differential)
{
    int16_t sample = 123;
    int32_t wideSample = 0;

    Adc singleEnded(OnConverter(16, false));
    converter.Sample = static_cast<int16_t>(50000);
    zassert_equal(singleEnded.SampleRaw(wideSample), ReturnCode::Success);
    zassert_equal(wideSample, 50000);
    zassert_equal(singleEnded.SampleRaw(sample), ReturnCode::OutOfRange, "gave %d", sample);
    zassert_equal(sample, 123);

    converter.Sample = INT16_MAX;
    zassert_equal(singleEnded.SampleRaw(sample), ReturnCode::Success);
    zassert_equal(sample, INT16_MAX);

    Adc differential(OnConverter(16, true));
    converter.Sample = -20000;
    zassert_equal(differential.SampleRaw(sample), ReturnCode::Success);
    zassert_equal(sample, -20000);
}

ZTEST(adc, test_a_differential_sample_can_be_negative)
{
    Adc adc(OnConverter(16, true));
    Voltage voltage;

    converter.Sample = -16384;
    zassert_equal(adc.SampleVoltage(voltage), ReturnCode::Success);
    zassert_true(IsNear(voltage.ToVolts(), -0.5F, 0.0015F), "%f V", (double) voltage.ToVolts());
}

ZTEST(adc, test_a_single_ended_sample_a_little_below_zero_stays_there)
{
    Adc adc(OnConverter(12, false));
    int16_t sample = 0;
    Voltage voltage;
    float value = -1;

    converter.Sample = -41;
    zassert_equal(adc.SampleRaw(sample), ReturnCode::Success);
    zassert_equal(sample, -41);

    zassert_equal(adc.SampleVoltage(voltage), ReturnCode::Success);
    zassert_true(IsNear(voltage.ToVolts(), -0.01F, 0.0015F), "%f V", (double) voltage.ToVolts());

    zassert_equal(adc.SampleRatio(value), ReturnCode::Success);
    zassert_equal(value, 0);
}

ZTEST(adc, test_the_older_name_samples_what_its_argument_asks_for)
{
    Adc adc(OnConverter(12, false));
    IAdc& base = adc;
    int32_t wideSample = 0;
    int16_t sample = 0;
    Voltage voltage;
    float value = 0;

    converter.Sample = 2048;
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
    zassert_equal(adc.Sample(wideSample), ReturnCode::Success);
    zassert_equal(base.Sample(sample), ReturnCode::Success);
    zassert_equal(base.Sample(voltage), ReturnCode::Success);
    zassert_equal(base.Sample(value), ReturnCode::Success);
    zassert_equal(adc.Sample(value), ReturnCode::Success);
#pragma GCC diagnostic pop

    zassert_equal(wideSample, 2048);
    zassert_equal(sample, 2048);
    zassert_true(voltage > Voltage::Zero());
    zassert_true(IsNear(value, 0.5F, 0.001F));
}

ZTEST(adc, test_a_read_that_fails_is_an_error_and_leaves_the_value)
{
    Adc adc(OnConverter(12, false));
    Voltage voltage = Voltage::FromVolts(5);
    float value = 5;
    int16_t sample = 5;

    converter.ReadError = -EIO;
    zassert_equal(adc.SampleVoltage(voltage), ReturnCode::IoError);
    zassert_equal(adc.SampleRatio(value), ReturnCode::IoError);
    zassert_equal(adc.SampleRaw(sample), ReturnCode::IoError);

    zassert_true(voltage == Voltage::FromVolts(5));
    zassert_equal(value, 5);
    zassert_equal(sample, 5);
}

ZTEST(adc, test_a_channel_is_set_up_once_and_again_after_an_error)
{
    Adc adc(OnConverter(12, false));
    Voltage voltage;

    converter.SetupError = -EIO;
    zassert_equal(adc.SampleVoltage(voltage), ReturnCode::IoError);
    zassert_equal(converter.Reads, 0, "read a channel that isn't set up");

    converter.SetupError = 0;
    zassert_equal(adc.SampleVoltage(voltage), ReturnCode::Success);
    zassert_equal(adc.SampleVoltage(voltage), ReturnCode::Success);
    zassert_equal(converter.Setups, 2);
    zassert_equal(converter.Reads, 2);
}
