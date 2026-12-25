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

    // True once the value is known to be in storage: one was loaded from there
    // whole, or this one was saved there. False while it's only the default,
    // as when storage holds nothing for the key, or holds something of another
    // size, or couldn't be read. A value that must never start over from its
    // default, such as a counter, is checked with this before it's used.
    bool IsStored() const
    {
        return _stored;
    }

protected:
    // The longest value that's read whole before it's taken, and the longest that can be throttled.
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

    // Takes a value that was loaded from storage, all of it. It's of GetValueLength().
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

    // Held while a throttled value is saved or any value is cleared, so that a reset can't be undone
    // by a save that was already under way. Zephyr's own settings lock is taken inside this one, and
    // a settings handler runs with that lock held. A handler that reset or flushed a setting would
    // take the two in the other order, and could deadlock with the auto-save.
    static Mutex _storageMutex;

    // Takes the stored value, read through Zephyr's callback. It's read aside
    // first and taken only if all of it came, so that a read that fails or
    // falls short leaves the value as it was, whole, and no longer known to
    // be in storage. Zephyr's error, or 0.
    int Load(settings_read_cb read, void* argument)
    {
        // The value waiting to be saved is newer than the stored one.
        if(_dirty)
        {
            return 0;
        }

        _stored = false;

        auto length = GetValueLength();
        Span<uint8_t> value(static_cast<uint8_t*>(GetValuePointer()), length);
        Array<uint8_t, MaxValueLength> buffer;
        auto aside = buffer.Take(length);

        // A value too long to read aside is read where it lies, as it always was.
        auto destination = aside.GetLength() == length ? aside : value;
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
            return 0;
        }

        _stored = true;

        return 0;
    }

    // Saves the value if it's waiting to be. It can be set again while storage is written, so a copy
    // is saved, and the value goes on waiting if it's no longer the one that was copied.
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
