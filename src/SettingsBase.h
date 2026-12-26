#pragma once

#include "Span.h"
#include "SettingBase.h"
#include "Timer.h"

namespace ZCore
{

class SettingsBase
{
public:
    // Not to be called from a settings handler, which could deadlock.
    static ReturnCode ResetAll()
    {
        auto result = ReturnCode::Success;

        for (auto* setting : _settings)
        {
            auto rc = setting->Reset();
            result = result == ReturnCode::Success ? rc : result;
        }

        return result;
    }

    // Saves what's still waiting for the auto-save. Not to be called from a settings handler, which could deadlock.
    static ReturnCode FlushAll()
    {
        auto result = ReturnCode::Success;

        for (auto* setting : _settings)
        {
            auto rc = setting->Flush();
            result = result == ReturnCode::Success ? rc : result;
        }

        return result;
    }

    // Zephyr gives only what follows the handler's own name in the key, so two handlers that use this can't have keys
    // that differ only in the handler's name.
    static int OnSet(const char* name, size_t len,
        settings_read_cb read_cb, void *cb_arg)
    {
        for (auto* setting : _settings)
        {
            const char* settingName = nullptr;
            auto* handler = settings_parse_and_lookup(setting->GetKey().GetData(), &settingName);

            if(handler != nullptr && IsSameName(settingName, name))
            {
                return LoadSetting(*setting, len, read_cb, cb_arg);
            }
        }

        return 0;
    }

protected:
    constexpr SettingsBase()
    {
    }

    // Loads the settings. With `subtree` (e.g. the app's own handler prefix) only
    // that subtree is loaded, which lets the application's values be read early
    // in boot, before subsystems whose own settings can't be loaded yet (the
    // Bluetooth subtree must wait for bt_enable()). With nullptr, everything.
    // It can be called again, and leaves alone a value that's waiting to be saved. But all of an app's settings have
    // to be in one list: a different one gives InvalidState.
    static ReturnCode Load(Span<SettingBase*> settings, const char* subtree = nullptr)
    {
        if(!_settings.IsEmpty() && !_settings.SequenceEquals(settings))
        {
            return ReturnCode::InvalidState;
        }

        auto rc = Initialize();
        CHECK_RETURN_CODE(rc);

        _settings = settings;

        auto err = subtree != nullptr ? settings_load_subtree(subtree) : settings_load();
        rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        return LoadUnhandled(subtree);
    }

private:
    static bool _initialized;
    static Span<SettingBase*> _settings;
    static Timer _autoSaveTimer;
    
    static ReturnCode Initialize()
    {
        if(_initialized)
        {
            return ReturnCode::Success;
        }
        
        auto err = settings_subsys_init();
        auto rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        rc = _autoSaveTimer.Expired.Subscribe(AutoSave);
        CHECK_RETURN_CODE(rc);

        rc = _autoSaveTimer.Start(SettingBase::AutoSavePeriod, TimerMode::Repeating);
        CHECK_RETURN_CODE(rc);

        _initialized = true;

        return ReturnCode::Success;
    }

    static ReturnCode AutoSave(void* context)
    {
        auto result = ReturnCode::Success;

        for (auto* setting : _settings)
        {
            auto rc = setting->AutoSave();
            result = result == ReturnCode::Success ? rc : result;
        }

        return result;
    }

    // Zephyr doesn't pass OnSet a key that no handler covers, such as one with no '/'.
    static ReturnCode LoadUnhandled(const char* subtree)
    {
        for (auto* setting : _settings)
        {
            if(!IsHandled(*setting))
            {
                auto err = settings_load_subtree_direct(subtree, OnLoadUnhandled, &subtree);
                return ErrorConverter::Convert(err);
            }
        }

        return ReturnCode::Success;
    }

    // Zephyr stops loading at anything but 0.
    static int OnLoadUnhandled(const char* name, size_t length, settings_read_cb read, void* argument,
        void* context)
    {
        auto* subtree = *static_cast<const char**>(context);

        for (auto* setting : _settings)
        {
            auto* key = setting->GetKey().GetData();
            const char* settingName = key;

            if(subtree != nullptr && !settings_name_steq(key, subtree, &settingName))
            {
                continue;
            }

            if(IsSameName(settingName, name) && !IsHandled(*setting))
            {
                LoadSetting(*setting, length, read, argument);
                return 0;
            }
        }

        return 0;
    }

    static bool IsHandled(SettingBase& setting)
    {
        return settings_parse_and_lookup(setting.GetKey().GetData(), nullptr) != nullptr;
    }

    // Zephyr takes anything but 0 as a failure and logs it.
    static int LoadSetting(SettingBase& setting, size_t length, settings_read_cb read, void* argument)
    {
        // The setting's type changed between firmware versions, or the entry is damaged.
        if(length != setting.GetValueLength())
        {
            return 0;
        }

        return setting.Load(read, argument);
    }

    // Zephyr gives null for the key that is the whole of a handler's or a subtree's name.
    static bool IsSameName(const char* name, const char* other)
    {
        if(name == nullptr || other == nullptr)
        {
            return name == other;
        }

        return String::FromNullTerminated(name) == String::FromNullTerminated(other);
    }
};

inline bool SettingsBase::_initialized = false;
inline Span<SettingBase*> SettingsBase::_settings;
inline Timer SettingsBase::_autoSaveTimer = Timer(HandlerContext::SystemWorkQueue);

}
