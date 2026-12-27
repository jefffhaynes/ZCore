#pragma once

#include "CoreString.h"
#include "ErrorConverter.h"
#include "Array.h"
#include "CriticalSection.h"
#include "Lock.h"
#include "Mutex.h"
#include "SaveMode.h"
#include "TimeSpan.h"
#include <algorithm>
#include <zephyr/settings/settings.h>

namespace ZCore
{

class SettingBase
{
friend class SettingsBase;

public:
    virtual ReturnCode Reset() = 0;

    StringLiteral GetKey() const
    {
        return _key;
    }

    // False while the value is only the default. Check this before using a value that must never start over.
    bool IsStored() const
    {
        return _stored;
    }

protected:
    // Some of Zephyr's storage can't take more.
    static constexpr uint32_t MaxValueLength = SETTINGS_MAX_VAL_LEN;

    static constexpr uint32_t ShortValueLength = 64;

    constexpr SettingBase(StringLiteral key, SaveMode saveMode) : _key(key), _throttle(saveMode == SaveMode::Throttled)
    {
    }

    [[deprecated("Pass a SaveMode.")]]
    constexpr SettingBase(StringLiteral key, bool throttle) : SettingBase(key, ToSaveMode(throttle))
    {
    }

    static constexpr SaveMode ToSaveMode(bool throttle)
    {
        return throttle ? SaveMode::Throttled : SaveMode::Immediate;
    }

    // Called after a value has been loaded from storage into GetValuePointer().
    // Implementations bring the value back into their valid range; storage is
    // not rewritten (the next Set() will).
    virtual void Sanitize()
    {
    }

    // What Save() was last given, for a throttled setting, which is saved later.
    virtual ReturnCode CopyValue(Span<uint8_t> destination)
    {
        Span<const uint8_t> value(static_cast<const uint8_t*>(GetValuePointer()), GetValueLength());

        CriticalSection section;
        return value.CopyTo(destination);
    }

    // `assign` changes the value in memory in one step with storage, or two threads could leave a different one in each.
    template<typename TAssign>
    ReturnCode Clear(TAssign assign)
    {
        // Not during a flush, which could put the value back.
        Lock lock(_storageMutex);

        auto err = settings_delete(_key.GetData());
        auto rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        CriticalSection section;

        _dirty = false;
        _stored = false;
        EndBackoff();
        assign();

        return ReturnCode::Success;
    }

    template<typename TAssign>
    ReturnCode Save(Span<const uint8_t> value, TAssign assign)
    {
        if (_throttle)
        {
            if (value.GetLength() > MaxValueLength)
            {
                return ReturnCode::InvalidLength;
            }

            CriticalSection section;

            _version++;
            _dirty = true;
            assign();

            return ReturnCode::Success;
        }

        Lock lock(_storageMutex);

        auto rc = SaveImpl(value);
        CHECK_RETURN_CODE(rc);

        CriticalSection section;
        assign();

        return ReturnCode::Success;
    }

    virtual ReturnCode TakeLoaded(Span<const uint8_t> loaded)
    {
        Span<uint8_t> value(static_cast<uint8_t*>(GetValuePointer()), GetValueLength());

        CriticalSection section;

        auto rc = loaded.CopyTo(value);
        CHECK_RETURN_CODE(rc);

        Sanitize();

        return ReturnCode::Success;
    }

    // This and SaveValue use a buffer on the stack. For a value over ShortValueLength, override both with a longer one.
    virtual int LoadValue(settings_read_cb read, void* argument)
    {
        Array<uint8_t, ShortValueLength> buffer;
        return LoadThrough(buffer, read, argument);
    }

    virtual ReturnCode SaveValue()
    {
        Array<uint8_t, ShortValueLength> buffer;
        return SaveThrough(buffer);
    }

    int LoadThrough(Span<uint8_t> buffer, settings_read_cb read, void* argument)
    {
        auto length = GetValueLength();
        auto aside = buffer.Take(length);

        // A longer value is read where it lies.
        auto destination = aside.GetLength() == length ? aside
            : Span<uint8_t>(static_cast<uint8_t*>(GetValuePointer()), length);
        auto count = read(argument, destination.GetData(), length);

        if(count < 0)
        {
            return static_cast<int>(count);
        }

        if(static_cast<uint32_t>(count) != length)
        {
            return 0;
        }

        if(aside.GetLength() != length)
        {
            Sanitize();
        }
        else if(TakeLoaded(aside) != ReturnCode::Success)
        {
            return -EBADMSG;
        }

        _stored = true;

        return 0;
    }

    ReturnCode SaveThrough(Span<uint8_t> buffer)
    {
        auto value = buffer.Take(GetValueLength());

        auto rc = CopyValue(value);
        CHECK_RETURN_CODE(rc);

        return SaveImpl(value);
    }

    virtual uint32_t GetValueLength() = 0;
    virtual void* GetValuePointer() = 0;

private:
    static constexpr TimeSpan AutoSavePeriod = TimeSpan::FromSeconds(3);

    // About an hour.
    static constexpr uint32_t MaxBackoff = 1200;

    StringLiteral _key;
    uint32_t _version = 0;
    bool _throttle;
    bool _dirty = false;
    bool _stored = false;

    // In auto-saves: how many to sit out after the last failure, and how many of those are left.
    uint32_t _backoff = 0;
    uint32_t _backoffLeft = 0;

    // Keeps a save that's under way from undoing a reset, or a later save. Zephyr's settings lock is taken inside this
    // one, so a settings handler, which runs with that held, could deadlock if it set, reset or flushed a setting.
    static Mutex _storageMutex;

    int Load(settings_read_cb read, void* argument)
    {
        // The value waiting to be saved is newer than the stored one.
        if(_dirty)
        {
            return 0;
        }

        _stored = false;

        return LoadValue(read, argument);
    }

    void EndBackoff()
    {
        _backoff = 0;
        _backoffLeft = 0;
    }

    // Full storage can erase all of its flash each time it refuses a value, so each failure doubles the wait. Setting
    // a new value doesn't shorten it.
    ReturnCode AutoSave()
    {
        // Before the lock, which another setting's save can hold for seconds while flash is erased.
        if(!_dirty)
        {
            return ReturnCode::Success;
        }

        Lock lock(_storageMutex);

        if(_backoffLeft > 0)
        {
            _backoffLeft--;
            return ReturnCode::Success;
        }

        auto rc = Flush();

        if(rc != ReturnCode::Success)
        {
            _backoff = std::min(2 * _backoff + 1, MaxBackoff);
            _backoffLeft = _backoff;
        }

        return rc;
    }

    // The value can be set again while it's copied or storage is written. Then it's still dirty, and is saved again.
    ReturnCode Flush()
    {
        Lock lock(_storageMutex);

        uint32_t version = 0;

        {
            CriticalSection section;

            if (!_dirty)
            {
                return ReturnCode::Success;
            }

            version = _version;
        }

        auto rc = SaveValue();
        CHECK_RETURN_CODE(rc);

        CriticalSection section;

        if (_version == version)
        {
            _dirty = false;
        }

        EndBackoff();

        return ReturnCode::Success;
    }

    ReturnCode SaveImpl(Span<const uint8_t> value)
    {
        auto err = settings_save_one(_key.GetData(), value.GetData(), value.GetLength());
        auto rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        _stored = true;

        return ReturnCode::Success;
    }
};

inline Mutex SettingBase::_storageMutex;

}
