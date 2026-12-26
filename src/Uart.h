#pragma once

#include <Device.h>
#include <Streams/OutputStream.h>
#include <Streams/InputStreamWithDataReceived.h>
#include <ErrorConverter.h>
#include <Queue.h>
#include <EventHandler.h>
#include <Work.h>
#include <CriticalSection.h>
#include <InterruptControl.h>
#include <Mutex.h>
#include <Semaphore.h>

#include <zephyr/drivers/uart.h>

struct pinctrl_dev_config;

namespace ZCore
{

#if defined(CONFIG_UART_NRFX_UARTE)
// used to set the baud rate
struct uarte_nrfx_config2 {
	NRF_UARTE_Type *uarte_regs; /* Instance address */
	uint32_t flags;
	bool disable_rx;
	const struct pinctrl_dev_config *pcfg;
#ifdef UARTE_ANY_ASYNC
	nrfx_timer_t timer;
#endif
};
#endif

// #pragma GCC push_options
// #pragma GCC optimize ("O0")

// A Uart with buffers of any size.
class UartBase : public Device, public OutputStream, public InputStreamWithDataReceived
{
public:
    UartBase(const UartBase&) = delete;
    UartBase& operator=(const UartBase&) = delete;
    UartBase(UartBase&&) = delete;
    UartBase& operator=(UartBase&&) = delete;

    ReturnCode Initialize()
    {
        if (_initialized)
        {
            return ReturnCode::Success;
        }

        auto rc = OnInitialize();
        CHECK_RETURN_CODE(rc);

        auto error = uart_irq_callback_user_data_set(GetDevice(), OnInterrupt, this);
        rc = ErrorConverter::Convert(error);
        CHECK_RETURN_CODE(rc);

        uart_irq_rx_enable(GetDevice());

        _initialized = true;

        return ReturnCode::Success;
    }

    virtual ReturnCode SetBaudRate(uint32_t baudRate)
    {
        auto rc = Initialize();
        CHECK_RETURN_CODE(rc);

#if defined(CONFIG_UART_NRFX_UARTE)
        // The nRF driver's uart_configure() only takes standard rates.
        auto* device = GetDevice();
        auto* config = static_cast<const struct uarte_nrfx_config2*>(device->config);
        auto* reg = static_cast<NRF_UARTE_Type*>(config->uarte_regs);

        uint64_t baseValue = static_cast<uint64_t>(baudRate) * (1ULL << 32) / 16000000;

        // Round the result to the nearest valid register boundary
        uint32_t roundedValue = (baseValue + 0x800) & 0xFFFFF000;

        reg->BAUDRATE = roundedValue;

        return ReturnCode::Success;
#else
        uart_config config;
        auto err = uart_config_get(GetDevice(), &config);
        rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        config.baudrate = baudRate;
        err = uart_configure(GetDevice(), &config);
        return ErrorConverter::Convert(err);
#endif
    }

    ReturnCode Read(Span<uint8_t> data, uint32_t& read) override
    {
        auto rc = Initialize();
        CHECK_RETURN_CODE(rc);

        CriticalSection cs;
        rc = _rxQueue.Dequeue(data, read);

        if (_isReceivePaused && !_rxQueue.IsFull())
        {
            _isReceivePaused = false;
            uart_irq_rx_enable(GetDevice());
        }

        return rc;
    }

    using InputStream::Read;

    ReturnCode Write(Span<const uint8_t> data) override
    {
        if (_writeTimeout > TimeSpan::Zero() && !InterruptControl::IsIsr())
        {
            return Write(data, _writeTimeout);
        }

        auto rc = Initialize();
        CHECK_RETURN_CODE(rc);

        CriticalSection cs;

        // Queued now, this would go out in the middle of the data of a write that's waiting for room.
        auto isRoomTaken = _roomWanted > 0 && !data.IsEmpty();
        rc = isRoomTaken ? ReturnCode::OutOfMemory : _txQueue.Enqueue(data);

        // Even if this wasn't queued, since a driver error turns the interrupt off with data still queued.
        if (!_txQueue.IsEmpty())
        {
            uart_irq_tx_enable(GetDevice());
        }

        return rc;
    }

    // Waits for room. `timeout` is how long the UART may take nothing, not a limit on the whole write.
    // `written` is how much was queued, which is sent even when the write fails.
    ReturnCode Write(Span<const uint8_t> data, TimeSpan timeout, uint32_t& written)
    {
        written = 0;

        auto rc = Initialize();
        CHECK_RETURN_CODE(rc);

        if (timeout > TimeSpan::Zero() && IsTransmitThread())
        {
            rc = WriteInTurn(data, TimeSpan::Zero(), written);
            return rc == ReturnCode::Timeout ? ReturnCode::InvalidState : rc;
        }

        return WriteInTurn(data, timeout, written);
    }

    ReturnCode Write(Span<const uint8_t> data, TimeSpan timeout)
    {
        uint32_t written = 0;
        return Write(data, timeout, written);
    }

    constexpr uint32_t GetAvailable() override
    {
        return _rxQueue.GetCount();
    }

protected:
    UartBase(const struct device* device, Span<uint8_t> readBuffer, Span<uint8_t> writeBuffer, TimeSpan writeTimeout)
        : Device(device), _rxQueue(readBuffer), _txQueue(writeBuffer), _writeTimeout(writeTimeout)
    {
        // Nobody else subscribes to it, so there's room.
        (void) _work.Worker.Subscribe<&UartBase::OnWork>(this);
    }

    ~UartBase()
    {
        Detach();
    }

    virtual ReturnCode OnInitialize()
    {
        return ReturnCode::Success;
    }

    virtual bool IsTransmitThread() const
    {
        return false;
    }

    // Called with interrupts locked when the driver said it was ready to send, and then took nothing.
    virtual void OnNothingTaken()
    {
    }

    // For the destructor of a derived class with members that the driver's calls use.
    void Detach()
    {
        if (!_initialized)
        {
            return;
        }

        _initialized = false;

        uart_irq_rx_disable(GetDevice());
        uart_irq_tx_disable(GetDevice());

        auto error = uart_irq_callback_user_data_set(GetDevice(), nullptr, nullptr);
        Debug::WriteIfError(ErrorConverter::Convert(error));
    }

private:
    bool _initialized = false;
    Queue<uint8_t> _rxQueue;
    bool _isReceivePaused = false;
    Queue<uint8_t> _txQueue;
    TimeSpan _writeTimeout;
    Work _work;

    Mutex _waitingWrite;

    // 0 when no write is waiting.
    uint32_t _roomWanted = 0;
    Semaphore _room;
    ReturnCode _transmitError = ReturnCode::Success;

    ReturnCode WriteInTurn(Span<const uint8_t> data, TimeSpan timeout, uint32_t& written)
    {
        auto rc = _waitingWrite.Lock(timeout);
        CHECK_RETURN_CODE(rc);

        rc = QueueAsRoomAppears(data, timeout, written);

        {
            CriticalSection cs;
            _roomWanted = 0;
        }

        (void) _waitingWrite.Unlock();

        return rc;
    }

    void OnInterrupt()
    {
        // Its result is no use: from Zephyr 4.5 there is none.
        uart_irq_update(GetDevice());

        if (uart_irq_rx_ready(GetDevice()))
        {
            auto rc = Receive();
            Debug::WriteIfError(rc);
        }

        if (uart_irq_tx_ready(GetDevice()))
        {
            auto rc = Transmit();
            Debug::WriteIfError(rc);
        }
    }

    ReturnCode Receive()
    {
        Array<uint8_t, 64> buffer;
        auto room = buffer.Take(GetReceiveRoom());

        if (room.IsEmpty())
        {
            return ReturnCode::Success;
        }

        auto read = uart_fifo_read(GetDevice(), room.GetData(), room.GetLength());

        if (read <= 0)
        {
            return ReturnCode::Success;
        }

        {
            // USB CDC ACM calls this from a thread, which a Read can interrupt.
            CriticalSection cs;
            auto rc = _rxQueue.Enqueue(room.Take(read));
            CHECK_RETURN_CODE(rc);
        }

        return _work.Run();
    }

    uint32_t GetReceiveRoom()
    {
        CriticalSection cs;

        if (_rxQueue.IsFull())
        {
            // Left on, the interrupt would fire until there was room. The next Read turns it back on.
            uart_irq_rx_disable(GetDevice());
            _isReceivePaused = true;
        }

        return _rxQueue.GetRoom();
    }

    ReturnCode Transmit()
    {
        auto data = _txQueue.Peek();
        auto sent = data.IsEmpty() ? 0 : uart_fifo_fill(GetDevice(), data.GetData(), data.GetLength());

        // USB CDC ACM calls this from a thread. A Write in an interrupt could then queue more after the queue was found
        // empty, and be left waiting with the transmit interrupt off.
        CriticalSection cs;

        if (sent < 0)
        {
            // Left on, the interrupt would fire forever. The next Write turns it back on.
            uart_irq_tx_disable(GetDevice());

            auto rc = ErrorConverter::Convert(sent);

            if (_roomWanted > 0)
            {
                _transmitError = rc;
                _room.Release();
            }

            return rc;
        }

        auto rc = _txQueue.Discard(sent);

        if (_txQueue.IsEmpty())
        {
            uart_irq_tx_disable(GetDevice());
        }
        else if (sent == 0)
        {
            OnNothingTaken();
        }

        if (_roomWanted > 0 && _txQueue.GetRoom() >= _roomWanted)
        {
            _room.Release();
        }

        return rc;
    }

    // Called with _waitingWrite held.
    ReturnCode QueueAsRoomAppears(Span<const uint8_t> data, TimeSpan timeout, uint32_t& written)
    {
        while (true)
        {
            uint32_t queued = 0;

            {
                CriticalSection cs;

                auto piece = data.Skip(written).Take(_txQueue.GetRoom());
                auto rc = _txQueue.Enqueue(piece);
                CHECK_RETURN_CODE(rc);

                written += piece.GetLength();
                queued = _txQueue.GetCount();

                _roomWanted = GetRoomWanted(data.GetLength() - written);
                _transmitError = ReturnCode::Success;

                if (!_txQueue.IsEmpty())
                {
                    uart_irq_tx_enable(GetDevice());
                }
            }

            if (written == data.GetLength())
            {
                return ReturnCode::Success;
            }

            // Going round again could keep the caller here for as long as the UART goes on making room.
            if (timeout <= TimeSpan::Zero())
            {
                return ReturnCode::Timeout;
            }

            auto rc = _room.Wait(timeout);

            CriticalSection cs;

            if (_transmitError != ReturnCode::Success)
            {
                return _transmitError;
            }

            // A slow UART isn't a stuck one.
            if (rc != ReturnCode::Success && _txQueue.GetCount() == queued)
            {
                return rc;
            }
        }
    }

    // Waking the write for every byte the UART takes would cost a context switch each.
    constexpr uint32_t GetRoomWanted(uint32_t left) const
    {
        auto half = (_txQueue.GetCapacity() + 1) / 2;
        return left < half ? left : half;
    }

    ReturnCode OnWork()
    {
        return _rxQueue.GetCount() > 0 ? DataReceived.Invoke() : ReturnCode::Success;
    }

    static void OnInterrupt(const struct device *device, void *ctx)
    {
        auto uart = static_cast<UartBase*>(ctx);
        uart->OnInterrupt();
    }
};

// A base class, so that the buffers are there before the UART that uses them.
template<uint32_t ReadBufferSize, uint32_t WriteBufferSize>
class UartBuffers
{
    static_assert(ReadBufferSize > 0 && WriteBufferSize > 0, "A UART can't do without either buffer");

protected:
    Array<uint8_t, ReadBufferSize> _readBuffer;
    Array<uint8_t, WriteBufferSize> _writeBuffer;
};

template<uint32_t ReadBufferSize = 512, uint32_t WriteBufferSize = ReadBufferSize>
class Uart : private UartBuffers<ReadBufferSize, WriteBufferSize>, public UartBase
{
public:
    // With a write timeout, Write(data) waits for room instead of refusing what doesn't fit.
    Uart(const struct device* device, TimeSpan writeTimeout = TimeSpan::Zero())
        : UartBase(device, this->_readBuffer, this->_writeBuffer, writeTimeout)
    {
    }
};

}

// #pragma GCC pop_options
