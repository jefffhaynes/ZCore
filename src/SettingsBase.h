#pragma once

#include "Span.h"
#include "SettingBase.h"
#include "Timer.h"

class SettingsBase
{
public:
    // Resets every setting it can, and returns the first error. Not to be called from a settings
    // handler, as SettingBase's storage lock explains.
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

    // Saves the throttled values still waiting for the auto-save, as before a deliberate reset.
    // Saves every one it can, and returns the first error. Not to be called from a settings handler.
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

    // The app's handler for its settings. Zephyr gives only what follows the handler's own name in
    // the key, and not which handler it's for, so two that use this can't have keys that differ
    // only in the handler's name.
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
    // It can be called again, and leaves alone a value that's waiting to be saved.
    static ReturnCode Load(Span<SettingBase*> settings, const char* subtree = nullptr)
    {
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

        rc = _autoSaveTimer.Start(TimeSpan::FromSeconds(3), TimerMode::Repeating);
        CHECK_RETURN_CODE(rc);

        _initialized = true;

        return ReturnCode::Success;
    }

    static ReturnCode AutoSave(void* context)
    {
        return FlushAll();
    }

    // Loads the settings that no handler covers, such as one whose key has no '/'. Zephyr doesn't
    // pass those to OnSet, so they take one more pass over storage, which is skipped if every
    // setting has a handler.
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

    // Called for each stored value in the subtree being loaded, with what follows the subtree in its
    // key, or with the whole key if there's no subtree. Zephyr stops loading at anything but 0.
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

    // What to return to Zephyr, which takes anything but 0 as a failure and logs it.
    static int LoadSetting(SettingBase& setting, size_t length, settings_read_cb read, void* argument)
    {
        // A stored value of a different size (the setting's type changed
        // between firmware versions, or the entry is damaged) would only
        // partially overwrite the default. Leave the default in place.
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
inline Timer SettingsBase::_autoSaveTimer = Timer(TimerOptions::Scheduled);
