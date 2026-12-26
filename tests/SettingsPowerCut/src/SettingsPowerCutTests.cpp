#include <zephyr/fs/nvs.h>
#include <zephyr/settings/settings.h>
#include <zephyr/stats/stats.h>
#include <zephyr/ztest.h>
#include <settings/settings_nvs.h>
#include "Setting.h"
#include "SettingsBase.h"

using namespace ZCore;

namespace
{
    class FlashNumber
    {
    public:
        FlashNumber(const char* group, StringLiteral name) : _name(name)
        {
            auto* header = stats_group_find(group);
            zassert_not_null(header);
            stats_walk(header, OnNumber, this);
            zassert_not_null(_number);
        }

        uint32_t Get() const
        {
            return *_number;
        }

        void Set(uint32_t value)
        {
            *_number = value;
        }

    private:
        StringLiteral _name;
        uint32_t* _number = nullptr;

        static int OnNumber(struct stats_hdr* header, void* context, const char* name, uint16_t offset)
        {
            auto* self = static_cast<FlashNumber*>(context);

            if(String::FromNullTerminated(name) == String(self->_name))
            {
                // Zephyr gives only an offset from the group's header.
                self->_number = reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(header) + offset);
            }

            return 0;
        }
    };

    // The flash write that the power goes at, and how many of its bytes are written.
    struct Cut
    {
        uint32_t Write;
        uint32_t Length;
    };

    class Power
    {
    public:
        static void CutAt(Cut cut)
        {
            FlashNumber lastWrite("flash_sim_thresholds", "max_write_calls");
            FlashNumber lastLength("flash_sim_thresholds", "max_len");

            _start = FlashNumber("flash_sim_stats", "flash_write_calls").Get();
            lastWrite.Set(_start + cut.Write);
            lastLength.Set(cut.Length);
        }

        // Returns the number of writes that were tried since CutAt.
        static uint32_t Restore()
        {
            auto writes = FlashNumber("flash_sim_stats", "flash_write_calls").Get() - _start;
            FlashNumber("flash_sim_thresholds", "max_write_calls").Set(0);

            Restart();

            return writes;
        }

        static void EraseStorage()
        {
            zassert_ok(nvs_clear(GetStorage()));
            Restart();
        }

    private:
        static inline uint32_t _start = 0;

        static struct nvs_fs* GetStorage()
        {
            void* storage = nullptr;
            zassert_ok(settings_storage_get(&storage));
            return static_cast<struct nvs_fs*>(storage);
        }

        // Zephyr's backend keeps in memory what it has written, so it has to read flash again too.
        static void Restart()
        {
            // Zephyr gives only the storage that's inside its backend.
            auto* backend = CONTAINER_OF(GetStorage(), struct settings_nvs, cf_nvs);
            zassert_ok(settings_nvs_backend_init(backend));
        }
    };

    struct Calibration
    {
        float Gain;
        float Offset;
        Array<int32_t, 5> Points;

        bool operator==(const Calibration& other) const
        {
            return Gain == other.Gain && Offset == other.Offset && Points.AsSpan().SequenceEquals(other.Points.AsSpan());
        }
    };

    constexpr Calibration Default = { 1, 0, {0, 0, 0, 0, 0} };
    constexpr Calibration Old = { 2, 3, {4, 5, 6, 7, 8} };
    constexpr Calibration New = { -20, -30, {-40, -50, -60, -70, -80} };

    Setting<Calibration> calibration("app/calibration", Default);
    Setting<float> gain("app/gain", Default.Gain);
    Setting<float> offset("app/offset", Default.Offset);

    // Loaded after the power is back, so what's found in them came from storage.
    Setting<Calibration> loadedCalibration("app/calibration", Default);
    Setting<float> loadedGain("app/gain", Default.Gain);
    Setting<float> loadedOffset("app/offset", Default.Offset);

    SettingBase* loaded[] = { &loadedCalibration, &loadedGain, &loadedOffset };

    class AppSettings : public SettingsBase
    {
    public:
        static ReturnCode Load()
        {
            return SettingsBase::Load(loaded);
        }
    };

    void* Setup()
    {
        zassert_equal(AppSettings::Load(), ReturnCode::Success);
        return nullptr;
    }

    // Loads as a start does, with nothing in memory but the defaults.
    void LoadAfresh()
    {
        loadedCalibration = Setting<Calibration>("app/calibration", Default);
        loadedGain = Setting<float>("app/gain", Default.Gain);
        loadedOffset = Setting<float>("app/offset", Default.Offset);

        zassert_equal(AppSettings::Load(), ReturnCode::Success);
    }

    // Saves once for every place the power can go, each time followed by a save that isn't cut.
    template <typename TPrepare, typename TSave, typename TCheck>
    void CutEverywhere(TPrepare prepare, TSave save, TCheck check)
    {
        constexpr uint32_t LongestWrite = 40;

        uint32_t writes = 0;
        uint32_t cut = 1;

        do
        {
            for(uint32_t length = 0; length < LongestWrite; length++)
            {
                Power::EraseStorage();
                prepare();

                Power::CutAt({ cut, length });
                save();
                writes = Power::Restore();

                LoadAfresh();
                check(cut > writes);

                save();
                Power::Restore();

                LoadAfresh();
                check(true);
            }

            cut++;
        }
        while(cut <= writes + 1);

        zassert_true(writes > 1, "A save that's one write to flash has nowhere to be cut");
    }
}

ZTEST_SUITE(settings_power_cut, NULL, Setup, NULL, NULL, NULL);

ZTEST(settings_power_cut, test_values_in_one_setting_are_all_old_or_all_new)
{
    uint32_t oldCount = 0;
    uint32_t newCount = 0;

    CutEverywhere(
        [] { zassert_equal(calibration.Set(Old), ReturnCode::Success); },
        [] { (void) calibration.Set(New); },
        [&](bool isWhole)
        {
            auto values = loadedCalibration.Get();

            zassert_true(loadedCalibration.IsStored());
            zassert_true(values == New || (values == Old && !isWhole));

            oldCount += values == Old;
            newCount += values == New;
        });

    zassert_true(oldCount > 0);
    zassert_true(newCount > 0);
}

ZTEST(settings_power_cut, test_values_saved_for_the_first_time_are_all_default_or_all_new)
{
    uint32_t defaultCount = 0;

    CutEverywhere(
        [] {},
        [] { (void) calibration.Set(New); },
        [&](bool isWhole)
        {
            auto values = loadedCalibration.Get();

            zassert_true(values == New || (values == Default && !isWhole));
            zassert_equal(loadedCalibration.IsStored(), values == New);

            defaultCount += values == Default;
        });

    zassert_true(defaultCount > 0);
}

// Shows that these tests do cut a save short.
ZTEST(settings_power_cut, test_values_in_a_setting_each_can_be_left_mixed)
{
    uint32_t mixedCount = 0;

    CutEverywhere(
        []
        {
            zassert_equal(gain.Set(Old.Gain), ReturnCode::Success);
            zassert_equal(offset.Set(Old.Offset), ReturnCode::Success);
        },
        []
        {
            (void) gain.Set(New.Gain);
            (void) offset.Set(New.Offset);
        },
        [&](bool isWhole)
        {
            auto isMixed = loadedGain.Get() == New.Gain && loadedOffset.Get() == Old.Offset;
            zassert_false(isMixed && isWhole);

            mixedCount += isMixed;
        });

    zassert_true(mixedCount > 0);
}

ZTEST(settings_power_cut, test_a_reset_leaves_all_the_values_or_none)
{
    uint32_t oldCount = 0;

    CutEverywhere(
        [] { zassert_equal(calibration.Set(Old), ReturnCode::Success); },
        [] { (void) calibration.Reset(); },
        [&](bool isWhole)
        {
            auto values = loadedCalibration.Get();

            zassert_true(values == Default || (values == Old && !isWhole));
            zassert_equal(loadedCalibration.IsStored(), values == Old);

            oldCount += values == Old;
        });

    zassert_true(oldCount > 0);
}
