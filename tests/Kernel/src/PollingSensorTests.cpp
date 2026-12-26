#include <optional>
#include <zephyr/ztest.h>
#include "Clock.h"
#include "PollingSensor.h"

using namespace ZCore;

namespace
{
    constexpr TimeSpan Period = TimeSpan::FromMilliseconds(100);
    constexpr TimeSpan ReadTime = Period / 2;

    struct Reads
    {
        uint32_t Started = 0;
        uint32_t Finished = 0;
        bool IsSlow = false;
        bool IsSensorGone = false;
    };

    // Stands for whatever a sensor reads with.
    struct Part
    {
        Reads& Owner;

        ~Part()
        {
            Owner.IsSensorGone = true;
        }
    };

    class Sensor : public PollingSensor
    {
    public:
        Sensor(Reads& reads) : PollingSensor(Period), _reads(reads), _part{reads}
        {
        }

        ~Sensor()
        {
            zassert_equal(StopSync(), ReturnCode::Success);
        }

    protected:
        ReturnCode OnRefresh() override
        {
            _reads.Started++;

            if(_reads.IsSlow)
            {
                Clock::Sleep(ReadTime);
            }

            zassert_false(_reads.IsSensorGone, "read with members that are gone");
            _reads.Finished++;

            return ReturnCode::Success;
        }

    private:
        Reads& _reads;
        Part _part;
    };
}

ZTEST_SUITE(polling_sensor, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(polling_sensor, test_a_destroyed_sensor_reads_no_more)
{
    Reads reads;
    std::optional<Sensor> sensor(std::in_place, reads);

    zassert_equal(sensor->Start(), ReturnCode::Success);
    Clock::Sleep(Period * 2 + ReadTime);
    zassert_equal(reads.Finished, 3);

    sensor.reset();
    Clock::Sleep(Period * 2);
    zassert_equal(reads.Started, 3);
}

ZTEST(polling_sensor, test_a_sensor_destroyed_during_a_read_waits_for_it)
{
    Reads reads;
    std::optional<Sensor> sensor(std::in_place, reads);

    zassert_equal(sensor->Start(), ReturnCode::Success);
    reads.IsSlow = true;
    Clock::Sleep(Period + ReadTime / 2);
    zassert_equal(reads.Started, 2);
    zassert_equal(reads.Finished, 1);

    sensor.reset();
    zassert_equal(reads.Finished, 2, "didn't wait");

    Clock::Sleep(Period * 2);
    zassert_equal(reads.Started, 2);
}
