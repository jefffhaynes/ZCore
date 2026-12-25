#include <atomic>
#include <zephyr/device.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/kernel.h>
#include <zephyr/ztest.h>
#include "Array.h"
#include "Clock.h"
#include "I2CDevice.h"
#include "Lock.h"
#include "MemoryMarshal.h"
#include "Mutex.h"
#include "Thread.h"

namespace
{
    constexpr uint8_t Address = 0x23;
    constexpr uint8_t Register = 0x10;
    constexpr uint8_t OtherRegister = 0x80;
    constexpr uint32_t StackSize = 2048;

    using Data = Array<uint8_t, 4>;

    // A bus with one device on it. Each of the device's registers holds its own address, a write's first byte
    // is the register the next read starts from, and a read moves on a register with every byte.
    class Bus
    {
    public:
        // What a transfer gives instead of taking place, when that's not 0.
        int Error = 0;

        uint32_t Transfers = 0;
        uint32_t Restarts = 0;
        uint32_t Stops = 0;

        void Reset()
        {
            Error = 0;
            Transfers = 0;
            Restarts = 0;
            Stops = 0;
            _register = 0;
        }

        int Transfer(Span<struct i2c_msg> messages)
        {
            // Held from the first message to the last, as a controller's driver holds its bus.
            Lock lock(_mutex);

            Transfers++;

            if(Error != 0)
            {
                return Error;
            }

            for(auto& message : messages)
            {
                // Time on the wire, long enough for another thread to get as far as waiting for the bus.
                Clock::Sleep(MessageTime);

                auto data = MemoryMarshal::AsSpan(message.buf, message.len);

                if((message.flags & I2C_MSG_READ) != 0)
                {
                    for(auto& value : data)
                    {
                        value = _register++;
                    }
                }
                else
                {
                    // Left where it was by a write of nothing.
                    (void) data.Get(0, _register);
                }

                Restarts += (message.flags & I2C_MSG_RESTART) != 0;
                Stops += (message.flags & I2C_MSG_STOP) != 0;
            }

            return 0;
        }

    private:
        static constexpr TimeSpan MessageTime = TimeSpan::FromMilliseconds(1);

        Mutex _mutex;
        uint8_t _register = 0;
    };

    Bus bus;

    int Transfer(const struct device*, struct i2c_msg* messages, uint8_t count, uint16_t)
    {
        return bus.Transfer(MemoryMarshal::AsSpan(messages, count));
    }

    DEVICE_API(i2c, api) =
    {
        .transfer = Transfer,
    };

    DEVICE_DEFINE(bus, "bus", nullptr, nullptr, nullptr, nullptr, POST_KERNEL, CONFIG_I2C_INIT_PRIORITY, &api);

    // What a read of `data` that starts at `first` gives.
    bool StartsAt(const Data& data, uint8_t first)
    {
        for(auto value : data)
        {
            if(value != first++)
            {
                return false;
            }
        }

        return true;
    }

    std::atomic<bool> isMeddling;

    // Another user of the same device, which keeps pointing it at a register of its own.
    ReturnCode Meddle()
    {
        I2CDevice device(DEVICE_GET(bus), Address);

        while(isMeddling)
        {
            auto rc = device.Write(OtherRegister);
            CHECK_RETURN_CODE(rc);
        }

        return ReturnCode::Success;
    }

    void Reset(void*)
    {
        bus.Reset();
    }

    // So that a test that stops early doesn't leave the other thread on the bus for the tests after it.
    void StopMeddling(void*)
    {
        isMeddling = false;
    }
}

ZTEST_SUITE(i2c_device, nullptr, nullptr, Reset, StopMeddling, nullptr);

ZTEST(i2c_device, test_a_register_read_gives_that_registers_data)
{
    I2CDevice device(DEVICE_GET(bus), Address);
    Data data = {};

    zassert_equal(device.Read(Register, data), ReturnCode::Success);
    zassert_true(StartsAt(data, Register), "read another register");
}

ZTEST(i2c_device, test_a_register_read_is_one_transfer)
{
    I2CDevice device(DEVICE_GET(bus), Address);
    Data data = {};

    zassert_equal(device.Read(Register, data), ReturnCode::Success);

    zassert_equal(bus.Transfers, 1, "let go of the bus between the register and its data");
    zassert_equal(bus.Restarts, 1);
    zassert_equal(bus.Stops, 1);
}

ZTEST(i2c_device, test_nothing_gets_between_a_register_and_its_data)
{
    static Thread<StackSize> meddler(Meddle);
    I2CDevice device(DEVICE_GET(bus), Address);

    isMeddling = true;
    zassert_equal(meddler.Start(), ReturnCode::Success);

    for(uint32_t round = 0; round < 50; round++)
    {
        Data data = {};

        zassert_equal(device.Read(Register, data), ReturnCode::Success);
        zassert_true(StartsAt(data, Register), "read the register another thread asked for");
    }

    isMeddling = false;
    zassert_equal(meddler.Join(), ReturnCode::Success);
    zassert_true(bus.Transfers > 50, "nothing else used the bus");
}

// What a device that wants a stop before it's read needs, as a register read gives it a repeated start.
ZTEST(i2c_device, test_a_write_then_a_read_stops_in_between)
{
    I2CDevice device(DEVICE_GET(bus), Address);
    Data data = {};

    zassert_equal(device.Write(Register), ReturnCode::Success);
    zassert_equal(device.Read(data), ReturnCode::Success);

    zassert_true(StartsAt(data, Register), "read another register");
    zassert_equal(bus.Transfers, 2);
    zassert_equal(bus.Restarts, 0);
    zassert_equal(bus.Stops, 2);
}

ZTEST(i2c_device, test_a_register_read_that_fails_is_an_error)
{
    I2CDevice device(DEVICE_GET(bus), Address);
    Data data = {};

    bus.Error = -EIO;
    zassert_not_equal(device.Read(Register, data), ReturnCode::Success);
}
