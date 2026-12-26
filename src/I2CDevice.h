#pragma once

#include "Device.h"
#include "Array.h"
#include "MemoryMarshal.h"
#include "ErrorConverter.h"
#include "I2CRegisterWidth.h"
#include "I2CStop.h"
#include "SpanWriter.h"

#include <zephyr/drivers/i2c.h>

namespace ZCore
{

class I2CDevice : public Device
{
public:
    I2CDevice(const struct device* device, uint8_t address, I2CRegisterWidth registerWidth = I2CRegisterWidth::OneByte)
        : Device(device), _address(address), _registerWidth(registerWidth)
    {
    }

    // With I2CStop::Omit, NotSupported unless CONFIG_I2C_ALLOW_NO_STOP_TRANSACTIONS is on: Zephyr would add one.
    ReturnCode Read(Span<uint8_t> buffer, I2CStop stop = I2CStop::Send) const
    {
        if(stop == I2CStop::Omit && !CanOmitStop)
        {
            return ReturnCode::NotSupported;
        }

        struct i2c_msg msg;

        msg.buf = buffer.GetData();
        msg.len = buffer.GetLength();
        msg.flags = I2C_MSG_READ;

        if(stop == I2CStop::Send)
        {
            msg.flags |= I2C_MSG_STOP;
        }

        auto err = i2c_transfer(GetDevice(), &msg, 1, _address);
        return ErrorConverter::Convert(err);
    }

    ReturnCode Write(Span<const uint8_t> buffer, I2CStop stop = I2CStop::Send) const
    {
        if(stop == I2CStop::Omit && !CanOmitStop)
        {
            return ReturnCode::NotSupported;
        }

        struct i2c_msg msg;

        msg.buf = const_cast<uint8_t*>(buffer.GetData());
        msg.len = buffer.GetLength();
        msg.flags = I2C_MSG_WRITE;

        if(stop == I2CStop::Send)
        {
            msg.flags |= I2C_MSG_STOP;
        }

        auto err = i2c_transfer(GetDevice(), &msg, 1, _address);
        return ErrorConverter::Convert(err);
    }

    [[deprecated("Pass an I2CStop, or nothing to end with a stop.")]]
    ReturnCode Read(Span<uint8_t> buffer, bool stop) const
    {
        return Read(buffer, stop ? I2CStop::Send : I2CStop::Omit);
    }

    [[deprecated("Pass an I2CStop, or nothing to end with a stop.")]]
    ReturnCode Write(Span<const uint8_t> buffer, bool stop) const
    {
        return Write(buffer, stop ? I2CStop::Send : I2CStop::Omit);
    }

    // Here and below, InvalidArgument for a register whose address is too long for the device.
    // In one transaction, with a repeated start. For a device that wants a stop there, write the address and then read.
    ReturnCode Read(uint16_t reg, Span<uint8_t> buffer) const
    {
        return BurstRead(reg, buffer);
    }

    // In one transaction. If that's more than 32 bytes with the address, Zephyr's driver gets them apart. The one for
    // nRF's TWIM then needs a zephyr,concat-buf-size in the devicetree that holds them all, or this gives NoSpace.
    ReturnCode Write(uint16_t reg, Span<const uint8_t> buffer) const
    {
        Array<uint8_t, BufferSize> joined;
        SpanWriter<uint8_t> writer(joined, Endianness::BigEndian);

        auto rc = WriteAddress(writer, reg);
        CHECK_RETURN_CODE(rc);

        auto address = writer.GetWrittenSpan();

        if(writer.Write(buffer) == ReturnCode::Success)
        {
            return Write(writer.GetWrittenSpan());
        }

        // Zephyr's messages have no const for what's only sent.
        auto* data = const_cast<uint8_t*>(buffer.GetData());

        struct i2c_msg messages[] =
        {
            { .buf = address.GetData(), .len = address.GetLength(), .flags = I2C_MSG_WRITE },
            { .buf = data, .len = buffer.GetLength(), .flags = I2C_MSG_WRITE | I2C_MSG_STOP }
        };

        auto err = i2c_transfer(GetDevice(), messages, ARRAY_SIZE(messages), _address);
        return ErrorConverter::Convert(err);
    }

    ReturnCode Read(uint16_t reg, uint8_t& value) const
    {
        return BurstRead(reg, MemoryMarshal::AsBytes(value));
    }

    ReturnCode Write(uint16_t reg, uint8_t value) const
    {
        return Write(reg, MemoryMarshal::AsConstBytes(value));
    }

    ReturnCode Write(uint8_t value) const
    {
        auto data = MemoryMarshal::AsConstBytes(value);
        return Write(data);
    }

    ReturnCode BurstRead(uint16_t reg, Span<uint8_t> buffer) const
    {
        Array<uint8_t, sizeof(reg)> address;
        SpanWriter<uint8_t> writer(address, Endianness::BigEndian);

        auto rc = WriteAddress(writer, reg);
        CHECK_RETURN_CODE(rc);

        auto err = i2c_write_read(GetDevice(), _address, address.AsSpan().GetData(), writer.GetWritten(), buffer.GetData(),
            buffer.GetLength());

        return ErrorConverter::Convert(err);
    }

private:
    static constexpr uint32_t BufferSize = 32;
    static constexpr bool CanOmitStop = IS_ENABLED(CONFIG_I2C_ALLOW_NO_STOP_TRANSACTIONS);

    uint8_t _address;
    I2CRegisterWidth _registerWidth;

    ReturnCode WriteAddress(SpanWriter<uint8_t>& writer, uint16_t reg) const
    {
        if(_registerWidth == I2CRegisterWidth::TwoBytes)
        {
            return writer.Write(reg);
        }

        if(reg > UINT8_MAX)
        {
            return ReturnCode::InvalidArgument;
        }

        return writer.Write(static_cast<uint8_t>(reg));
    }
};

}
