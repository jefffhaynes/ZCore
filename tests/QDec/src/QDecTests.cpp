#include <optional>
#include <zephyr/device.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/irq_offload.h>
#include <zephyr/kernel.h>
#include <zephyr/ztest.h>
#include "ErrorConverter.h"
#include "QDec.h"
#include "TimeHelper.h"

using namespace ZCore;

namespace
{
    // As Zephyr's nRF driver does since 4.0, it signals new data from an interrupt, but gives only what the last fetch
    // took.
    class Shaft
    {
    public:
        int FetchResult = 0;

        bool HasOverflowed = false;

        uint32_t TriggersSet = 0;

        int Fetch()
        {
            if(FetchResult != 0)
            {
                return FetchResult;
            }

            _fetched = _turned;
            _turned = 0;

            // The driver says so once, on a fetch that has still taken what was counted.
            if(HasOverflowed)
            {
                HasOverflowed = false;
                return -EOVERFLOW;
            }

            return 0;
        }

        int Get(struct sensor_value* value) const
        {
            value->val1 = _fetched;
            value->val2 = 0;
            return 0;
        }

        void SetTrigger(const struct sensor_trigger* trigger, sensor_trigger_handler_t handler)
        {
            _trigger = trigger;
            _handler = handler;
            TriggersSet++;
        }

        bool HasHandler() const
        {
            return _handler != nullptr;
        }

        void Turn(int degrees)
        {
            _turned += degrees;
            irq_offload(OnInterrupt, this);
        }

        void Reset()
        {
            FetchResult = 0;
            HasOverflowed = false;
            TriggersSet = 0;
            _turned = 0;
            _fetched = 0;
        }

    private:
        int _turned = 0;
        int _fetched = 0;
        const struct sensor_trigger* _trigger = nullptr;
        sensor_trigger_handler_t _handler = nullptr;

        static void OnInterrupt(const void* context);
    };

    Shaft shaft;

    int Fetch(const struct device*, enum sensor_channel)
    {
        return shaft.Fetch();
    }

    int Get(const struct device*, enum sensor_channel channel, struct sensor_value* value)
    {
        return channel == SENSOR_CHAN_ROTATION ? shaft.Get(value) : -ENOTSUP;
    }

    int SetTrigger(const struct device*, const struct sensor_trigger* trigger, sensor_trigger_handler_t handler)
    {
        shaft.SetTrigger(trigger, handler);
        return 0;
    }

    DEVICE_API(sensor, api) =
    {
        .trigger_set = SetTrigger,
        .sample_fetch = Fetch,
        .channel_get = Get,
    };

    DEVICE_DEFINE(shaft, "shaft", nullptr, nullptr, nullptr, nullptr, POST_KERNEL, CONFIG_SENSOR_INIT_PRIORITY,
        &api);

    void Shaft::OnInterrupt(const void* context)
    {
        auto self = static_cast<const Shaft*>(context);

        if(self->HasHandler())
        {
            self->_handler(DEVICE_GET(shaft), self->_trigger);
        }
    }

    struct Updates
    {
        uint32_t Count = 0;
        bool InInterrupt = false;
        Angle Last;

        ReturnCode OnUpdated(Angle value)
        {
            Count++;
            InInterrupt = k_is_in_isr();
            Last = value;
            return ReturnCode::Success;
        }
    };

    bool IsAt(Angle angle, float degrees)
    {
        return (angle - Angle::FromDegrees(degrees)).Magnitude() < Angle::FromDegrees(0.01f);
    }

    void Reset(void*)
    {
        shaft.Reset();
    }
}

ZTEST_SUITE(qdec, nullptr, nullptr, Reset, nullptr, nullptr);

ZTEST(qdec, test_turning_the_shaft_moves_the_value)
{
    QDec qdec(DEVICE_GET(shaft), HandlerContext::Interrupt);
    Updates updates;

    zassert_equal(qdec.ValueUpdated.Subscribe<&Updates::OnUpdated>(&updates), ReturnCode::Success);
    zassert_equal(qdec.Initialize(), ReturnCode::Success);
    zassert_true(IsAt(qdec.GetValue(), 0));

    shaft.Turn(30);
    zassert_true(IsAt(qdec.GetValue(), 30), "didn't follow the first turn");
    zassert_equal(updates.Count, 1);
    zassert_true(IsAt(updates.Last, 30), "updated with something else");

    shaft.Turn(15);
    zassert_true(IsAt(qdec.GetValue(), 45), "didn't add the second turn to the first");

    shaft.Turn(-60);
    zassert_true(IsAt(qdec.GetValue(), -15), "didn't turn back");
    zassert_equal(updates.Count, 3);
    zassert_true(IsAt(updates.Last, -15), "updated with something else");
}

ZTEST(qdec, test_a_decoder_is_initialized_once)
{
    QDec qdec(DEVICE_GET(shaft), HandlerContext::Interrupt);

    zassert_equal(qdec.Initialize(), ReturnCode::Success);
    shaft.Turn(30);

    zassert_equal(qdec.Initialize(), ReturnCode::Success);
    zassert_equal(shaft.TriggersSet, 1);
    zassert_true(IsAt(qdec.GetValue(), 30));
}

ZTEST(qdec, test_scheduled_updates_leave_the_interrupt)
{
    QDec qdec(DEVICE_GET(shaft), HandlerContext::SystemWorkQueue);
    Updates updates;

    zassert_equal(qdec.ValueUpdated.Subscribe<&Updates::OnUpdated>(&updates), ReturnCode::Success);
    zassert_equal(qdec.Initialize(), ReturnCode::Success);

    shaft.Turn(30);
    k_sleep(TimeHelper::ToTimeout(TimeSpan::FromMilliseconds(20)));

    zassert_equal(updates.Count, 1);
    zassert_false(updates.InInterrupt, "updated in the interrupt");
    zassert_true(IsAt(updates.Last, 30), "updated with something else");
}

ZTEST(qdec, test_older_forms_update_where_they_did)
{
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
    QDec unspecified(DEVICE_GET(shaft));
#pragma GCC diagnostic pop
    QDec direct(DEVICE_GET(shaft), QDecOptions::None);
    QDec scheduled(DEVICE_GET(shaft), QDecOptions::Scheduled);

    // The driver keeps one handler, so each takes it over from the last.
    auto isUpdatedInInterrupt = [](QDec& qdec)
    {
        Updates updates;
        zassert_equal(qdec.ValueUpdated.Subscribe<&Updates::OnUpdated>(&updates), ReturnCode::Success);
        zassert_equal(qdec.Initialize(), ReturnCode::Success);

        shaft.Turn(30);
        k_sleep(TimeHelper::ToTimeout(TimeSpan::FromMilliseconds(20)));
        zassert_equal(updates.Count, 1);

        return updates.InInterrupt;
    };

    zassert_true(isUpdatedInInterrupt(unspecified));
    zassert_true(isUpdatedInInterrupt(direct));
    zassert_false(isUpdatedInInterrupt(scheduled));
}

ZTEST(qdec, test_a_failed_fetch_leaves_the_value)
{
    QDec qdec(DEVICE_GET(shaft), HandlerContext::Interrupt);
    zassert_equal(qdec.Initialize(), ReturnCode::Success);

    shaft.Turn(30);

    shaft.FetchResult = -EIO;
    shaft.Turn(10);
    zassert_true(IsAt(qdec.GetValue(), 30), "moved by a reading that failed");
}

ZTEST(qdec, test_an_overflow_keeps_the_steps_that_were_counted)
{
    QDec qdec(DEVICE_GET(shaft), HandlerContext::Interrupt);
    Updates updates;

    zassert_equal(qdec.ValueUpdated.Subscribe<&Updates::OnUpdated>(&updates), ReturnCode::Success);
    zassert_equal(qdec.Initialize(), ReturnCode::Success);

    shaft.Turn(30);

    shaft.HasOverflowed = true;
    shaft.Turn(10);
    zassert_true(IsAt(qdec.GetValue(), 40), "dropped the steps counted before an overflow");
    zassert_equal(updates.Count, 2);

    shaft.Turn(5);
    zassert_true(IsAt(qdec.GetValue(), 45), "didn't carry on after an overflow");
}

ZTEST(qdec, test_a_destroyed_decoder_leaves_the_driver)
{
    std::optional<QDec> qdec(std::in_place, DEVICE_GET(shaft), HandlerContext::Interrupt);
    zassert_equal(qdec->Initialize(), ReturnCode::Success);
    zassert_true(shaft.HasHandler());

    qdec.reset();
    zassert_false(shaft.HasHandler(), "the driver can still call it");
}
