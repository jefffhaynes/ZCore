#pragma once

#include <type_traits>
#include <zephyr/sys/atomic.h>
#include "Array.h"

class IPool
{
public:
    virtual ~IPool() = default;

    virtual void Retain(int index) = 0;
    virtual void Release(int index) = 0;
};

template<typename T>
class PoolItemHandle
{
public:
    constexpr PoolItemHandle() : _item(nullptr), _pool(nullptr), _index(0)
    {
    }

    constexpr PoolItemHandle(T* item, IPool* pool, int index)
        : _item(item), _pool(pool), _index(index)
    {
    }

    constexpr ~PoolItemHandle()
    {
        Release();
    }

    constexpr PoolItemHandle(const PoolItemHandle&) = delete;
    constexpr PoolItemHandle& operator=(const PoolItemHandle&) = delete;

    constexpr PoolItemHandle(PoolItemHandle&& other)
        : _item(other._item), _pool(other._pool), _index(other._index)
    {
        other._item = nullptr;
        other._pool = nullptr;
    }

    constexpr PoolItemHandle& operator=(PoolItemHandle&& other)
    {
        if (this != &other)
        {
            Release();
            _item = other._item;
            _pool = other._pool;
            _index = other._index;
            other._item = nullptr;
            other._pool = nullptr;
        }

        return *this;
    }

    constexpr T& Get() { return *_item; }
    constexpr const T& Get() const { return *_item; }
    constexpr bool IsValid() const { return _item != nullptr; }

    // Another handle on the same item, which goes back to the pool once all of its handles have gone.
    constexpr PoolItemHandle Share() const
    {
        if (_pool != nullptr)
        {
            _pool->Retain(_index);
        }

        return PoolItemHandle(_item, _pool, _index);
    }

private:
    constexpr void Release()
    {
        if (_pool != nullptr)
        {
            _pool->Release(_index);
            _item = nullptr;
            _pool = nullptr;
        }
    }

    T* _item;
    IPool* _pool;
    int _index;
};

// How many handles there are on a pool's item. They can come and go on any thread or in an interrupt, so the
// count changes atomically, except in a constant expression, which can't use atomics. These are Zephyr's own
// atomics, since a core without atomic instructions, such as a Cortex-M0, has no std::atomic_ref to link to.
class PoolItemHandleCount
{
public:
    // Counts the first handle. False if there already is one.
    constexpr bool TryClaim()
    {
        if (std::is_constant_evaluated())
        {
            if (_count != 0)
            {
                return false;
            }

            _count = 1;
            return true;
        }

        return atomic_cas(&_count, 0, 1);
    }

    constexpr void Add()
    {
        if (std::is_constant_evaluated())
        {
            ++_count;
            return;
        }

        atomic_inc(&_count);
    }

    constexpr void Remove()
    {
        if (std::is_constant_evaluated())
        {
            --_count;
            return;
        }

        atomic_dec(&_count);
    }

private:
    atomic_t _count = 0;
};

template<typename T, int Size>
class Pool : public IPool
{
public:
    using Handle = PoolItemHandle<T>;

    constexpr ~Pool() = default;

    constexpr ReturnCode Acquire(PoolItemHandle<T>& outHandle)
    {
        int index = 0;

        for (auto& slot : _slots)
        {
            if (slot.Handles.TryClaim())
            {
                outHandle = PoolItemHandle<T>(&slot.Item, this, index);
                return ReturnCode::Success;
            }

            ++index;
        }

        return ReturnCode::OutOfMemory;
    }

    constexpr void Retain(int index) override
    {
        for (auto& slot : GetSlot(index))
        {
            slot.Handles.Add();
        }
    }

    constexpr void Release(int index) override
    {
        for (auto& slot : GetSlot(index))
        {
            slot.Handles.Remove();
        }
    }

private:
    friend class PoolItemHandle<T>;

    struct Slot
    {
        T Item{};
        PoolItemHandleCount Handles;
    };

    Array<Slot, Size> _slots;

    // The slot at `index`, or none if it's out of range.
    constexpr Span<Slot> GetSlot(int index)
    {
        return _slots.Skip(index).Take(1);
    }
};
