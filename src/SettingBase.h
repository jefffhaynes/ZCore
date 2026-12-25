#pragma once

#include "CoreString.h"
#include "ErrorConverter.h"
#include "Array.h"
#include "CriticalSection.h"
#include "Lock.h"
#include "Mutex.h"
#include <zephyr/settings/settings.h>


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
    static constexpr uint32_t MaxValueLength = 64;

    constexpr SettingBase(StringLiteral key, bool throttle) : _key(key), _throttle(throttle)
    {
    }

    // Called after a value has been loaded from storage into GetValuePointer().
    // Implementations bring the value back into their valid range; storage is
    // not rewritten (the next Set() will).
    virtual void Sanitize()
    {
    }

    ReturnCode Clear()
    {
        // Not during a flush, which could put the value back.
        Lock lock(_storageMutex);

        auto err = settings_delete(_key.GetData());
        auto rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        _dirty = false;
        _stored = false;

        return ReturnCode::Success;
    }

    ReturnCode Save(Span<const uint8_t> value)
    {
        if (_throttle)
        {
            CriticalSection section;

            auto rc = value.CopyTo(_valueBuffer.AsSpan());
            CHECK_RETURN_CODE(rc);

            _valueLength = value.GetLength();
            _version++;
            _dirty = true;

            return ReturnCode::Success;
        }

        return SaveImpl(value);
    }

    virtual ReturnCode TakeLoaded(Span<const uint8_t> loaded)
    {
        Span<uint8_t> value(static_cast<uint8_t*>(GetValuePointer()), GetValueLength());
        auto rc = loaded.CopyTo(value);
        CHECK_RETURN_CODE(rc);

        Sanitize();

        return ReturnCode::Success;
    }

    virtual uint32_t GetValueLength() = 0;
    virtual void* GetValuePointer() = 0;

private:
    StringLiteral _key;
    Array<uint8_t, MaxValueLength> _valueBuffer;
    uint32_t _valueLength = 0;
    uint32_t _version = 0;
    bool _throttle;
    bool _dirty = false;
    bool _stored = false;

    // Keeps a save that's under way from undoing a reset. Zephyr's own settings lock is taken inside this one, so a
    // settings handler, which runs with that lock held, could deadlock if it reset or flushed a setting.
    static Mutex _storageMutex;

    int Load(settings_read_cb read, void* argument)
    {
        // The value waiting to be saved is newer than the stored one.
        if(_dirty)
        {
            return 0;
        }

        _stored = false;

        auto length = GetValueLength();
        Array<uint8_t, MaxValueLength> buffer;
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

    // The value can be set again while storage is written, so a copy is saved.
    ReturnCode Flush()
    {
        Lock lock(_storageMutex);

        Array<uint8_t, MaxValueLength> value;
        uint32_t length = 0;
        uint32_t version = 0;

        {
            CriticalSection section;

            if (!_dirty)
            {
                return ReturnCode::Success;
            }

            length = _valueLength;
            version = _version;

            auto rc = _valueBuffer.Take(length).CopyTo(value.AsSpan());
            CHECK_RETURN_CODE(rc);
        }

        auto rc = SaveImpl(value.Take(length));
        CHECK_RETURN_CODE(rc);

        CriticalSection section;

        if (_version == version)
        {
            _dirty = false;
        }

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
