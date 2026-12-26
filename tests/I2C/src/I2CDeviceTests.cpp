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
#include "SpanWriter.h"
#include "Thread.h"

using namespace ZCore;

namespace
{
    constexpr uint8_t Address = 0x23;
    constexpr uint8_t Register = 0x10;
    constexpr uint8_t OtherRegister = 0x80;
    constexpr uint32_t StackSize = 2048;

    constexpr uint16_t WideRegister = 0x3510;

    using Data = Array<uint8_t, 4>;

    // Each of the device's registers holds the low byte of its own address, and a read moves on a register with every byte.
    class Bus
    {
    public:
        int Error = 0;

        uint32_t Transfers = 0;
        uint32_t Restarts = 0;
        uint32_t Stops = 0;
        uint32_t Messages = 0;

        // Of a register's address.
        uint32_t Width = 1;

        void Reset()
        {
            Error = 0;
            Messages = 0;
            Width = 1;
            _written.Reset();
            Transfers = 0;
            Restarts = 0;
            Stops = 0;
            _register = 0;
        }

        // All that's been written, addresses too.
        Span<const uint8_t> GetWritten()
        {
            return _written.GetWrittenSpan();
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
                    (void) _written.Write(data);

                    // Left where it was by a write of nothing.
                    (void) data.Get(Width - 1, _register);
                }

                Messages++;
                Restarts += (message.flags & I2C_MSG_RESTART) != 0;
                Stops += (message.flags & I2C_MSG_STOP) != 0;
            }

            return 0;
        }

    private:
        static constexpr TimeSpan MessageTime = TimeSpan::FromMilliseconds(1);

        Mutex _mutex;
        uint8_t _register = 0;
        Array<uint8_t, 256> _bytes;
        SpanWriter<uint8_t> _written{_bytes};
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

    template<uint32_t Length>
    Array<uint8_t, Length> Count()
    {
        Array<uint8_t, Length> data;
        uint8_t next = 0;

        for(auto& value : data)
        {
            value = next++;
        }

        return data;
    }

    // Whether the one transaction was the address and then the data, with nothing in between.
    bool WroteAtOnce(Span<const uint8_t> address, Span<const uint8_t> data)
    {
        auto written = bus.GetWritten();

        return bus.Transfers == 1 && bus.Restarts == 0 && bus.Stops == 1
            && written.Take(address.GetLength()).SequenceEquals(address)
            && written.Skip(address.GetLength()).SequenceEquals(data);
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

    // A test that stops early would leave the other thread on the bus.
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

// CONFIG_I2C_ALLOW_NO_STOP_TRANSACTIONS is off, as it is by default.
ZTEST(i2c_device, test_a_stop_cannot_be_left_out)
{
    I2CDevice device(DEVICE_GET(bus), Address);
    Data data = {};

    zassert_equal(device.Read(data, I2CStop::Omit), ReturnCode::NotSupported);
    zassert_equal(device.Write(data, I2CStop::Omit), ReturnCode::NotSupported);
    zassert_equal(bus.Transfers, 0);
}

ZTEST(i2c_device, test_a_bool_still_says_whether_to_stop)
{
    I2CDevice device(DEVICE_GET(bus), Address);
    Data data = {};

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
    zassert_equal(device.Read(data, false), ReturnCode::NotSupported);
    zassert_equal(device.Write(data, false), ReturnCode::NotSupported);
    zassert_equal(device.Write(data, true), ReturnCode::Success);
    zassert_equal(device.Read(data, true), ReturnCode::Success);
#pragma GCC diagnostic pop
    zassert_equal(bus.Stops, 2);
}

ZTEST(i2c_device, test_a_register_read_that_fails_is_an_error)
{
    I2CDevice device(DEVICE_GET(bus), Address);
    Data data = {};

    bus.Error = -EIO;
    zassert_not_equal(device.Read(Register, data), ReturnCode::Success);
}

ZTEST(i2c_device, test_a_register_can_be_read_and_written_by_the_byte)
{
    I2CDevice device(DEVICE_GET(bus), Address);
    uint8_t value = 0;

    zassert_equal(device.Read(Register, value), ReturnCode::Success);
    zassert_equal(value, Register);

    bus.Reset();
    zassert_equal(device.Write(Register, OtherRegister), ReturnCode::Success);

    const Array<uint8_t, 1> address = { Register };
    const Array<uint8_t, 1> data = { OtherRegister };
    zassert_true(WroteAtOnce(address, data));
}

// Some drivers can't join two messages, or need a buffer for it.
ZTEST(i2c_device, test_a_short_register_write_is_one_message)
{
    I2CDevice device(DEVICE_GET(bus), Address);
    const Array<uint8_t, 1> address = { Register };
    auto data = Count<31>();

    zassert_equal(device.Write(Register, data), ReturnCode::Success);

    zassert_equal(bus.Messages, 1);
    zassert_true(WroteAtOnce(address, data));
}

ZTEST(i2c_device, test_a_register_write_can_be_long)
{
    I2CDevice device(DEVICE_GET(bus), Address);
    const Array<uint8_t, 1> address = { Register };

    zassert_equal(device.Write(Register, Count<32>()), ReturnCode::Success);
    zassert_true(WroteAtOnce(address, Count<32>()));

    bus.Reset();
    zassert_equal(device.Write(Register, Count<200>()), ReturnCode::Success);
    zassert_true(WroteAtOnce(address, Count<200>()));
}

ZTEST(i2c_device, test_a_register_can_have_an_address_of_two_bytes)
{
    I2CDevice device(DEVICE_GET(bus), Address, I2CRegisterWidth::TwoBytes);
    const Array<uint8_t, 2> address = { 0x35, 0x10 };
    Data data = {};
    uint8_t value = 0;

    bus.Width = 2;
    zassert_equal(device.Read(WideRegister, data), ReturnCode::Success);
    zassert_true(StartsAt(data, 0x10), "read another register");
    zassert_true(bus.GetWritten().SequenceEquals(address));
    zassert_equal(bus.Restarts, 1);

    zassert_equal(device.Read(WideRegister + 1, value), ReturnCode::Success);
    zassert_equal(value, 0x11);

    bus.Reset();
    zassert_equal(device.Write(WideRegister, Count<30>()), ReturnCode::Success);
    zassert_equal(bus.Messages, 1);
    zassert_true(WroteAtOnce(address, Count<30>()));

    bus.Reset();
    zassert_equal(device.Write(WideRegister, Count<31>()), ReturnCode::Success);
    zassert_true(WroteAtOnce(address, Count<31>()));

    // One that would fit a byte still takes two.
    const Array<uint8_t, 2> low = { 0, Register };
    const Array<uint8_t, 1> single = { OtherRegister };
    bus.Reset();
    zassert_equal(device.Write(Register, OtherRegister), ReturnCode::Success);
    zassert_true(WroteAtOnce(low, single));
}

ZTEST(i2c_device, test_a_register_beyond_the_devices_addresses_is_refused)
{
    I2CDevice device(DEVICE_GET(bus), Address);
    Data data = {};

    zassert_equal(device.Read(WideRegister, data), ReturnCode::InvalidArgument);
    zassert_equal(device.Write(WideRegister, data), ReturnCode::InvalidArgument);
    zassert_equal(bus.Transfers, 0);
}

ZTEST(i2c_device, test_a_long_register_write_that_fails_is_an_error)
{
    I2CDevice device(DEVICE_GET(bus), Address);

    // As nRF's driver does when its own buffer is too short to join the messages.
    bus.Error = -ENOSPC;
    zassert_equal(device.Write(Register, Count<200>()), ReturnCode::NoSpace);
}
