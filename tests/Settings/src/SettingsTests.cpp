#include <zephyr/kernel.h>
#include <zephyr/settings/settings.h>
#include <zephyr/ztest.h>
#include "Clock.h"
#include "Setting.h"
#include "SettingsBase.h"

using namespace ZCore;

namespace
{
    // Long enough for the auto-save to have come round.
    constexpr TimeSpan AutoSavePeriod = TimeSpan::FromSeconds(4);

    struct Entry
    {
        String Key;
        Array<uint8_t, SETTINGS_MAX_VAL_LEN> Value;
        uint32_t Length = 0;
    };

    class Storage
    {
    public:
        static inline StringLiteral Failing;
        static inline StringLiteral Unreadable;
        static inline TimeSpan WriteTime = TimeSpan::Zero();
        static inline uint32_t Writes = 0;
        static inline uint32_t Failures = 0;

        static void Register()
        {
            _interface.csi_load = Load;
            _interface.csi_save = Save;
            _store.cs_itf = &_interface;

            settings_src_register(&_store);
            settings_dst_register(&_store);
        }

        static void Clear()
        {
            Failing = StringLiteral();
            Unreadable = StringLiteral();
            WriteTime = TimeSpan::Zero();
            Writes = 0;
            Failures = 0;

            for(auto& entry : _entries)
            {
                entry = Entry();
            }
        }

        template<typename T>
        static void Put(StringLiteral key, T value)
        {
            zassert_ok(Write(key, MemoryMarshal::AsConstBytesUnsafe(value)));
        }

        // As a setting of several values stores them, with their CRC-32.
        template<typename T>
        static void PutChecked(StringLiteral key, T values)
        {
            Array<uint8_t, sizeof(T) + sizeof(uint32_t)> record;
            SpanWriter<uint8_t> writer(record);
            auto bytes = MemoryMarshal::AsConstBytesUnsafe(values);

            zassert_equal(writer.Write(bytes), ReturnCode::Success);
            zassert_equal(writer.Write(Crc32<>::Calculate(bytes)), ReturnCode::Success);
            zassert_ok(Write(key, record.AsSpan()));
        }

        static void Damage(StringLiteral key)
        {
            for(auto& entry : _entries)
            {
                if(entry.Key == key)
                {
                    uint8_t first = 0;
                    zassert_true(entry.Value.TryGet(0, first));
                    zassert_true(entry.Value.TrySet(0, first ^ 1));
                }
            }
        }

        static Span<const uint8_t> GetBytes(StringLiteral key)
        {
            for(auto& entry : _entries)
            {
                if(entry.Key == key)
                {
                    return entry.Value.Take(entry.Length);
                }
            }

            return Span<const uint8_t>();
        }

        static Nullable<int32_t> Get(StringLiteral key)
        {
            for(auto& entry : _entries)
            {
                int32_t value = 0;

                if(entry.Key == key && entry.Length == sizeof(value))
                {
                    zassert_equal(entry.Value.Take(entry.Length).CopyTo(MemoryMarshal::AsBytes(value)), ReturnCode::Success);
                    return value;
                }
            }

            return Nullable<int32_t>();
        }

    private:
        static inline Array<Entry, 16> _entries;
        static inline struct settings_store_itf _interface = {};
        static inline struct settings_store _store = {};

        static int Write(String key, Span<const uint8_t> value)
        {
            for(auto& entry : _entries)
            {
                if(entry.Key == key || entry.Key.IsEmpty())
                {
                    entry.Key = value.IsEmpty() ? String() : key;
                    entry.Length = value.GetLength();
                    return value.CopyTo(entry.Value.AsSpan()) == ReturnCode::Success ? 0 : -EINVAL;
                }
            }

            return -ENOSPC;
        }

        static int Save(struct settings_store*, const char* name, const char* value, size_t length)
        {
            auto key = String::FromNullTerminated(name);

            if(!Failing.IsEmpty() && key == String(Failing))
            {
                Failures++;
                return -ENOSPC;
            }

            auto err = Write(key, Span<const char>(value, length).AsConstBytes());
            Writes++;

            if(WriteTime > TimeSpan::Zero())
            {
                Clock::Sleep(WriteTime);
            }

            return err;
        }

        static int Load(struct settings_store*, const struct settings_load_arg* argument)
        {
            for(auto& entry : _entries)
            {
                if(!entry.Key.IsEmpty())
                {
                    settings_call_set_handler(entry.Key.GetData(), entry.Length, Read, &entry, argument);
                }
            }

            return 0;
        }

        static ssize_t Read(void* context, void* data, size_t length)
        {
            auto* entry = static_cast<Entry*>(context);

            if(!Unreadable.IsEmpty() && entry->Key == String(Unreadable))
            {
                return -EIO;
            }

            Span<uint8_t> destination(static_cast<uint8_t*>(data), length);
            auto value = entry->Value.Take(entry->Length).Take(length);
            return value.CopyTo(destination) == ReturnCode::Success ? static_cast<ssize_t>(value.GetLength()) : -EINVAL;
        }
    };

    constexpr int32_t Default = -1;

    Setting<int32_t> gain("app/gain", Default);
    Setting<int32_t> leftGain("app/left/gain", Default);
    Setting<int32_t> rightGain("app/right/gain", Default);
    Setting<int32_t> mode("mode", Default);
    Setting<int32_t> bare("bare", Default);
    Setting<int32_t> looseTrim("loose/trim", Default);
    Setting<int32_t> level("app/level", Default, SaveMode::Throttled);
    Setting<int32_t> balance("app/balance", Default, SaveMode::Throttled);
    Setting<TimeSpan> runTime("app/runtime", TimeSpan::Zero(), SaveMode::Throttled);

    static_assert(sizeof(Setting<uint8_t>) < 64, "A setting holds a copy of what it saves");

    enum class Curve : uint8_t
    {
        Linear,
        Square
    };

    // Has padding between its values.
    struct Calibration
    {
        Curve Shape;
        float Gain;
        TimeSpan Delay;
        Array<int16_t, 3> Points;
        bool IsInverted;

        bool operator==(const Calibration& other) const
        {
            return Shape == other.Shape && Gain == other.Gain && Delay == other.Delay
                && Points.AsSpan().SequenceEquals(other.Points.AsSpan()) && IsInverted == other.IsInverted;
        }
    };

    constexpr Calibration DefaultCalibration = { Curve::Linear, 1, TimeSpan::Zero(), {0, 0, 0}, false };
    constexpr Calibration NewCalibration = { Curve::Square, 2, TimeSpan::FromSeconds(3), {4, 5, 6}, true };

    struct Limits
    {
        int32_t Low;
        int32_t High;
    };

    Limits Constrain(Limits limits)
    {
        Range<int32_t> range(0, 100);
        auto low = range.Clamp(limits.Low);
        return { low, Range<int32_t>(low, 100).Clamp(limits.High) };
    }

    Setting<Calibration> calibration("app/calibration", DefaultCalibration);
    Setting<Calibration> throttledCalibration("app/throttled", DefaultCalibration, SaveMode::Throttled);
    Setting<Limits> limits("app/limits", { 10, 20 }, Constrain);

    // As long as a setting can be, with its CRC.
    typedef Array<uint8_t, SETTINGS_MAX_VAL_LEN - sizeof(uint32_t)> Table;
    Setting<Table> table("app/table", Table());
    Setting<Table> throttledTable("app/throttledtable", Table(), SaveMode::Throttled);

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
    Setting<int32_t> olderLevel("app/older/level", Default, true);
    Setting<int32_t> olderGain("app/older/gain", Default, Range<int32_t>(-1, 10), false);
    Setting<Limits> olderLimits("app/older/limits", { 10, 20 }, Constrain, true);
    Setting<Calibration> olderCalibration("app/older/calibration", DefaultCalibration, true);
#pragma GCC diagnostic pop

    // The nested settings come before the one whose key ends the same, so that a match on the key's
    // last part alone would find them first.
    SettingBase* all[] = { &leftGain, &rightGain, &gain, &mode, &bare, &looseTrim, &level, &balance,
        &runTime, &calibration, &throttledCalibration, &limits, &table, &throttledTable, &olderLevel, &olderGain,
        &olderLimits, &olderCalibration };

    class AppSettings : public SettingsBase
    {
    public:
        static ReturnCode LoadOther()
        {
            static Setting<int32_t> other("other", Default);
            static SettingBase* others[] = { &other };

            return SettingsBase::Load(others);
        }

        static ReturnCode Load(const char* subtree = nullptr)
        {
            return SettingsBase::Load(all, subtree);
        }
    };

    K_THREAD_STACK_DEFINE(stack, 2048);
    struct k_thread thread;

    // Of a lower priority than the test's.
    void StartThread(k_thread_entry_t entry)
    {
        k_thread_create(&thread, stack, K_THREAD_STACK_SIZEOF(stack), entry, nullptr, nullptr, nullptr,
            K_LOWEST_APPLICATION_THREAD_PRIO, 0, K_NO_WAIT);
    }

    // Not through a setting, which would keep the others from storage too.
    K_WORK_DEFINE(slowSave, [](struct k_work*)
    {
        int32_t value = 1;
        (void) settings_save_one("app/gain", &value, sizeof(value));
    });

    K_WORK_DEFINE(nothing, [](struct k_work*) {});

    void WaitForAutoSave()
    {
        Clock::Sleep(AutoSavePeriod);
    }

    void* Setup()
    {
        zassert_equal(AppSettings::Load(), ReturnCode::Success);
        return nullptr;
    }

    void Before(void*)
    {
        Storage::Clear();
        zassert_equal(SettingsBase::ResetAll(), ReturnCode::Success);
        Storage::Clear();
    }
}

extern "C" int settings_backend_init()
{
    Storage::Register();
    return 0;
}

SETTINGS_STATIC_HANDLER_DEFINE(app, "app", nullptr, SettingsBase::OnSet, nullptr, nullptr);

// Its one setting's key is the whole of its name. Nothing handles "bare" or "loose".
SETTINGS_STATIC_HANDLER_DEFINE(mode, "mode", nullptr, SettingsBase::OnSet, nullptr, nullptr);

ZTEST_SUITE(settings, nullptr, Setup, Before, nullptr, nullptr);

ZTEST(settings, test_every_key_loads_its_own_value)
{
    Storage::Put("app/gain", 1);
    Storage::Put("app/left/gain", 2);
    Storage::Put("app/right/gain", 3);
    Storage::Put("mode", 4);
    Storage::Put("bare", 5);
    Storage::Put("loose/trim", 6);

    zassert_equal(AppSettings::Load(), ReturnCode::Success);

    zassert_equal(gain.Get(), 1);
    zassert_equal(leftGain.Get(), 2);
    zassert_equal(rightGain.Get(), 3);
    zassert_equal(mode.Get(), 4);
    zassert_equal(bare.Get(), 5);
    zassert_true(bare.IsStored());
    zassert_equal(looseTrim.Get(), 6);
    zassert_equal(level.Get(), Default);
    zassert_false(level.IsStored());
}

ZTEST(settings, test_a_key_with_nothing_to_match_is_ignored)
{
    Storage::Put("app/other", 1);
    Storage::Put("app/left", 2);
    Storage::Put("bare/gain", 3);
    Storage::Put("loose", 4);
    Storage::Put("trim", 5);

    zassert_equal(AppSettings::Load(), ReturnCode::Success);

    for(auto* setting : Span<SettingBase*>(all))
    {
        zassert_false(setting->IsStored());
    }

    zassert_equal(gain.Get(), Default);
}

ZTEST(settings, test_a_subtree_loads)
{
    Storage::Put("app/gain", 1);
    Storage::Put("app/left/gain", 2);
    Storage::Put("mode", 3);
    Storage::Put("bare", 4);
    Storage::Put("loose/trim", 5);

    zassert_equal(AppSettings::Load("app"), ReturnCode::Success);

    zassert_equal(gain.Get(), 1);
    zassert_equal(leftGain.Get(), 2);
    zassert_equal(mode.Get(), Default);
    zassert_equal(bare.Get(), Default);
    zassert_equal(looseTrim.Get(), Default);

    // Subtrees that no handler covers.
    zassert_equal(AppSettings::Load("loose"), ReturnCode::Success);
    zassert_equal(looseTrim.Get(), 5);
    zassert_equal(bare.Get(), Default);

    zassert_equal(AppSettings::Load("bare"), ReturnCode::Success);
    zassert_equal(bare.Get(), 4);
}

ZTEST(settings, test_a_value_that_cant_be_read_doesnt_stop_the_rest)
{
    Storage::Put("bare", 1);
    Storage::Put("loose/trim", 2);
    Storage::Unreadable = "bare";

    zassert_equal(AppSettings::Load(), ReturnCode::Success);

    zassert_equal(bare.Get(), Default);
    zassert_false(bare.IsStored());
    zassert_equal(looseTrim.Get(), 2);
}

ZTEST(settings, test_settings_can_be_loaded_many_times)
{
    Storage::Put("app/gain", 1);

    for(uint32_t i = 0; i < 10; i++)
    {
        zassert_equal(AppSettings::Load(), ReturnCode::Success);
    }

    zassert_equal(gain.Get(), 1);

    zassert_equal(level.Set(2), ReturnCode::Success);
    WaitForAutoSave();
    zassert_true(Storage::Get("app/level") == 2);
    zassert_equal(Storage::Writes, 1);
}

ZTEST(settings, test_loading_keeps_a_value_waiting_to_be_saved)
{
    Storage::Put("app/level", 1);
    zassert_equal(level.Set(2), ReturnCode::Success);

    zassert_equal(AppSettings::Load(), ReturnCode::Success);
    zassert_equal(level.Get(), 2);

    zassert_equal(SettingsBase::FlushAll(), ReturnCode::Success);
    zassert_true(Storage::Get("app/level") == 2);

    // Saved now, so what's in storage counts again.
    Storage::Put("app/level", 3);
    zassert_equal(AppSettings::Load(), ReturnCode::Success);
    zassert_equal(level.Get(), 3);
}

ZTEST(settings, test_a_value_set_during_its_save_is_saved_next)
{
    Storage::WriteTime = TimeSpan::FromMilliseconds(100);
    zassert_equal(level.Set(1), ReturnCode::Success);

    while(Storage::Writes == 0)
    {
        Clock::Sleep(TimeSpan::FromMilliseconds(10));
    }

    zassert_equal(level.Set(2), ReturnCode::Success);
    WaitForAutoSave();

    zassert_true(Storage::Get("app/level") == 2);
    zassert_equal(Storage::Writes, 2);

    zassert_equal(SettingsBase::FlushAll(), ReturnCode::Success);
    zassert_equal(Storage::Writes, 2);
}

ZTEST(settings, test_the_auto_save_doesnt_wait_with_nothing_to_save)
{
    Storage::WriteTime = AutoSavePeriod + TimeSpan::FromSeconds(1);
    StartThread([](void*, void*, void*) { (void) gain.Set(1); });
    WaitForAutoSave();

    // Runs only if the auto-save, on the same work queue, isn't waiting for that save.
    k_work_submit(&nothing);
    Clock::Sleep(TimeSpan::FromMilliseconds(10));
    zassert_false(k_work_is_pending(&nothing));

    zassert_ok(k_thread_join(&thread, K_SECONDS(2)));
    zassert_equal(gain.Get(), 1);
}

ZTEST(settings, test_a_reset_during_a_flush_takes_effect)
{
    constexpr TimeSpan Moment = TimeSpan::FromMilliseconds(10);

    zassert_equal(level.Set(1), ReturnCode::Success);

    // One save keeps storage busy, and a flush waits behind it with the value it's about to save.
    Storage::WriteTime = TimeSpan::FromMilliseconds(100);
    k_work_submit(&slowSave);
    Clock::Sleep(Moment);

    StartThread([](void*, void*, void*) { (void) SettingsBase::FlushAll(); });
    Clock::Sleep(Moment);

    // This thread's priority is the higher, so it would get to storage first.
    zassert_equal(level.Reset(), ReturnCode::Success);
    zassert_ok(k_thread_join(&thread, K_SECONDS(1)));

    zassert_equal(level.Get(), Default);
    zassert_false(level.IsStored());
    zassert_false(Storage::Get("app/level").HasValue());
}

ZTEST(settings, test_a_setting_that_cant_be_saved_doesnt_hold_up_the_rest)
{
    Storage::Failing = "app/level";
    zassert_equal(level.Set(1), ReturnCode::Success);
    zassert_equal(balance.Set(2), ReturnCode::Success);

    WaitForAutoSave();
    zassert_true(Storage::Get("app/balance") == 2);
    zassert_false(Storage::Get("app/level").HasValue());

    // It's still waiting, and saved once it can be.
    Storage::Failing = StringLiteral();
    zassert_equal(SettingsBase::FlushAll(), ReturnCode::Success);
    zassert_true(Storage::Get("app/level") == 1);
}

ZTEST(settings, test_a_setting_that_cant_be_saved_is_tried_less_and_less)
{
    Storage::Failing = "app/level";
    zassert_equal(level.Set(1), ReturnCode::Success);

    // It sits out one auto-save after the first try and three after the second, so the third try is the seventh.
    Clock::Sleep(TimeSpan::FromSeconds(17));
    zassert_equal(Storage::Failures, 2);

    // Neither a new value nor another setting changes that.
    zassert_equal(level.Set(2), ReturnCode::Success);
    zassert_equal(balance.Set(3), ReturnCode::Success);
    WaitForAutoSave();
    zassert_equal(Storage::Failures, 3);
    zassert_true(Storage::Get("app/balance") == 3);

    // A flush doesn't wait, and once it's saved the setting is as good as any.
    Storage::Failing = StringLiteral();
    zassert_equal(SettingsBase::FlushAll(), ReturnCode::Success);
    zassert_true(Storage::Get("app/level") == 2);

    zassert_equal(level.Set(4), ReturnCode::Success);
    WaitForAutoSave();
    zassert_true(Storage::Get("app/level") == 4);
}

ZTEST(settings, test_two_threads_set_the_same_value)
{
    // The first to set it is still in storage when the second does.
    Storage::WriteTime = TimeSpan::FromMilliseconds(100);
    StartThread([](void*, void*, void*) { (void) gain.Set(1); });
    Clock::Sleep(TimeSpan::FromMilliseconds(10));

    Storage::WriteTime = TimeSpan::Zero();
    zassert_equal(gain.Set(2), ReturnCode::Success);
    zassert_ok(k_thread_join(&thread, K_SECONDS(1)));

    zassert_true(Storage::Get("app/gain") == 2);
    zassert_equal(gain.Get(), 2);
}

ZTEST(settings, test_a_value_set_during_a_reset_is_kept)
{
    zassert_equal(gain.Set(1), ReturnCode::Success);

    Storage::WriteTime = TimeSpan::FromMilliseconds(100);
    StartThread([](void*, void*, void*) { (void) gain.Reset(); });
    Clock::Sleep(TimeSpan::FromMilliseconds(10));

    Storage::WriteTime = TimeSpan::Zero();
    zassert_equal(gain.Set(2), ReturnCode::Success);
    zassert_ok(k_thread_join(&thread, K_SECONDS(1)));

    zassert_true(Storage::Get("app/gain") == 2);
    zassert_true(gain.IsStored());
    zassert_equal(gain.Get(), 2);
}

ZTEST(settings, test_a_second_list_is_refused)
{
    zassert_equal(AppSettings::LoadOther(), ReturnCode::InvalidState);

    zassert_equal(level.Set(1), ReturnCode::Success);
    zassert_equal(SettingsBase::FlushAll(), ReturnCode::Success);
    zassert_true(Storage::Get("app/level") == 1);
}

ZTEST(settings, test_a_bool_still_throttles_a_setting)
{
    zassert_equal(olderLevel.Set(1), ReturnCode::Success);
    zassert_equal(olderLimits.Set({ 1, 2 }), ReturnCode::Success);
    zassert_equal(olderCalibration.Set(NewCalibration), ReturnCode::Success);
    zassert_equal(Storage::Writes, 0);

    zassert_equal(olderGain.Set(20), ReturnCode::Success);
    zassert_equal(Storage::Writes, 1);
    zassert_true(Storage::Get("app/older/gain") == 10);

    WaitForAutoSave();
    zassert_equal(Storage::Writes, 4);
    zassert_true(Storage::Get("app/older/level") == 1);
}

ZTEST(settings, test_flushing_saves_at_once)
{
    zassert_equal(level.Set(1), ReturnCode::Success);
    zassert_equal(balance.Set(2), ReturnCode::Success);
    zassert_false(Storage::Get("app/level").HasValue());

    Storage::Failing = "app/level";
    zassert_not_equal(SettingsBase::FlushAll(), ReturnCode::Success);
    zassert_true(Storage::Get("app/balance") == 2);

    Storage::Failing = StringLiteral();
    zassert_equal(SettingsBase::FlushAll(), ReturnCode::Success);
    zassert_true(Storage::Get("app/level") == 1);
}

ZTEST(settings, test_resetting_goes_on_past_a_failure)
{
    zassert_equal(leftGain.Set(1), ReturnCode::Success);
    zassert_equal(gain.Set(2), ReturnCode::Success);

    Storage::Failing = "app/left/gain";
    zassert_not_equal(SettingsBase::ResetAll(), ReturnCode::Success);

    zassert_equal(leftGain.Get(), 1);
    zassert_equal(gain.Get(), Default);
    zassert_false(Storage::Get("app/gain").HasValue());
}

ZTEST(settings, test_several_values_are_saved_in_one_write)
{
    zassert_true(calibration.Get() == DefaultCalibration);

    zassert_equal(calibration.Set(NewCalibration), ReturnCode::Success);

    zassert_true(calibration.Get() == NewCalibration);
    zassert_true(calibration.IsStored());
    zassert_equal(Storage::Writes, 1);
    zassert_equal(Storage::GetBytes("app/calibration").GetLength(), sizeof(Calibration) + sizeof(uint32_t));
}

ZTEST(settings, test_several_values_load_as_they_were_saved)
{
    Storage::PutChecked("app/calibration", NewCalibration);

    zassert_equal(AppSettings::Load(), ReturnCode::Success);

    zassert_true(calibration.Get() == NewCalibration);
    zassert_true(calibration.IsStored());
}

ZTEST(settings, test_several_values_can_be_throttled)
{
    zassert_equal(throttledCalibration.Set(NewCalibration), ReturnCode::Success);
    zassert_true(throttledCalibration.Get() == NewCalibration);
    zassert_equal(Storage::Writes, 0);

    WaitForAutoSave();
    zassert_equal(Storage::Writes, 1);

    zassert_equal(calibration.Set(NewCalibration), ReturnCode::Success);
    zassert_true(Storage::GetBytes("app/throttled").SequenceEquals(Storage::GetBytes("app/calibration")));
}

ZTEST(settings, test_the_newest_of_several_throttled_values_is_saved)
{
    for(int64_t minutes = 1; minutes <= 3; minutes++)
    {
        zassert_equal(runTime.Set(TimeSpan::FromMinutes(minutes)), ReturnCode::Success);
    }

    zassert_equal(Storage::Writes, 0);
    WaitForAutoSave();
    zassert_equal(Storage::Writes, 1);

    auto saved = UnitHelper::ToRawValue(TimeSpan::FromMinutes(3));
    zassert_true(Storage::GetBytes("app/runtime").SequenceEquals(MemoryMarshal::AsConstBytes(saved)));
}

ZTEST(settings, test_several_values_reset_together)
{
    zassert_equal(calibration.Set(NewCalibration), ReturnCode::Success);
    zassert_equal(calibration.Reset(), ReturnCode::Success);

    zassert_true(calibration.Get() == DefaultCalibration);
    zassert_false(calibration.IsStored());
    zassert_true(Storage::GetBytes("app/calibration").IsEmpty());
}

ZTEST(settings, test_several_values_are_kept_if_they_cant_be_saved)
{
    Storage::Failing = "app/calibration";

    zassert_equal(calibration.Set(NewCalibration), ReturnCode::NoSpace);
    zassert_true(calibration.Get() == DefaultCalibration);
}

ZTEST(settings, test_several_values_are_kept_if_they_cant_be_loaded)
{
    Storage::PutChecked("app/calibration", NewCalibration);
    Storage::Unreadable = "app/calibration";

    zassert_equal(AppSettings::Load(), ReturnCode::Success);

    zassert_true(calibration.Get() == DefaultCalibration);
    zassert_false(calibration.IsStored());

    // A value of another size.
    Storage::Unreadable = StringLiteral();
    Storage::Put("app/calibration", 1.0f);

    zassert_equal(AppSettings::Load(), ReturnCode::Success);

    zassert_true(calibration.Get() == DefaultCalibration);
    zassert_false(calibration.IsStored());
}

ZTEST(settings, test_several_values_are_constrained_when_set_and_when_loaded)
{
    zassert_equal(limits.Set({ 50, 40 }), ReturnCode::Success);
    zassert_equal(limits.Get().Low, 50);
    zassert_equal(limits.Get().High, 50);

    const Limits constrained = { 50, 50 };
    zassert_true(Storage::GetBytes("app/limits").Take(sizeof(Limits)).SequenceEquals(MemoryMarshal::AsConstBytesUnsafe(constrained)));

    Storage::PutChecked("app/limits", Limits{ -5, 500 });
    zassert_equal(AppSettings::Load(), ReturnCode::Success);
    zassert_equal(limits.Get().Low, 0);
    zassert_equal(limits.Get().High, 100);
}

ZTEST(settings, test_padding_between_the_values_isnt_saved)
{
    Array<uint8_t, sizeof(Calibration) + sizeof(uint32_t)> first;

    for(uint8_t between : { 0x00, 0xA5 })
    {
        Calibration values;
        MemoryMarshal::AsBytesUnsafe(values).Fill(between);
        values.Shape = Curve::Square;
        values.Gain = 2;
        values.Delay = TimeSpan::FromSeconds(3);
        values.Points = {4, 5, 6};
        values.IsInverted = true;

        zassert_equal(calibration.Set(values), ReturnCode::Success);

        if(between == 0x00)
        {
            zassert_equal(Storage::GetBytes("app/calibration").CopyTo(first.AsSpan()), ReturnCode::Success);
        }
    }

    zassert_true(Storage::GetBytes("app/calibration").SequenceEquals(first.AsSpan()));
}

ZTEST(settings, test_values_saved_apart_can_be_gathered_into_one)
{
    Storage::Put("app/left/gain", 30);
    Storage::Put("app/right/gain", 60);
    zassert_equal(AppSettings::Load(), ReturnCode::Success);
    zassert_false(limits.IsStored());

    zassert_equal(limits.Set({ leftGain.Get(), rightGain.Get() }), ReturnCode::Success);

    zassert_equal(AppSettings::Load(), ReturnCode::Success);
    zassert_true(limits.IsStored());
    zassert_equal(limits.Get().Low, 30);
    zassert_equal(limits.Get().High, 60);
}

ZTEST(settings, test_the_longest_values_are_saved_and_loaded)
{
    Table values;
    uint8_t next = 1;

    for(auto& value : values)
    {
        value = next++;
    }

    zassert_equal(table.Set(values), ReturnCode::Success);
    zassert_equal(throttledTable.Set(values), ReturnCode::Success);
    zassert_equal(Storage::Writes, 1);

    WaitForAutoSave();
    zassert_equal(Storage::Writes, 2);

    for(auto key : { StringLiteral("app/table"), StringLiteral("app/throttledtable") })
    {
        zassert_equal(Storage::GetBytes(key).GetLength(), SETTINGS_MAX_VAL_LEN);
        zassert_true(Storage::GetBytes(key).Take(values.GetLength()).SequenceEquals(values.AsSpan()));
    }

    values.Fill(7);
    Storage::PutChecked("app/table", values);
    Storage::PutChecked("app/throttledtable", values);
    zassert_equal(AppSettings::Load(), ReturnCode::Success);
    zassert_true(table.Get().SequenceEquals(values.AsSpan()));
    zassert_true(throttledTable.Get().SequenceEquals(values.AsSpan()));

    Storage::Damage("app/table");
    zassert_equal(AppSettings::Load(), ReturnCode::Success);
    zassert_false(table.IsStored());
    zassert_true(throttledTable.IsStored());
}

// A change to what's stored would lose the values that earlier firmware saved.
ZTEST(settings, test_several_values_are_stored_with_their_crc32)
{
    // Two little-endian 50s, and what zlib's crc32 gives for them.
    const Array<uint8_t, 12> expected = { 0x32, 0, 0, 0, 0x32, 0, 0, 0, 0x43, 0xBB, 0xE8, 0xF8 };

    zassert_equal(limits.Set({ 50, 50 }), ReturnCode::Success);

    zassert_true(Storage::GetBytes("app/limits").SequenceEquals(expected.AsSpan()));
}

ZTEST(settings, test_damaged_values_arent_loaded)
{
    Storage::PutChecked("app/calibration", NewCalibration);
    Storage::Damage("app/calibration");
    Storage::Put("app/gain", 1);

    zassert_equal(AppSettings::Load(), ReturnCode::Success);

    zassert_true(calibration.Get() == DefaultCalibration);
    zassert_false(calibration.IsStored());
    zassert_equal(gain.Get(), 1);
}
