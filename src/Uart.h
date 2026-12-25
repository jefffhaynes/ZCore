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

class Uart : public Device, public OutputStream, public InputStreamWithDataReceived
{
public:
    // With a write timeout, a write waits for room in the transmit queue, as the Write that takes a timeout
    // does. Without one it refuses what doesn't fit.
    Uart(const struct device* device, TimeSpan writeTimeout = TimeSpan::Zero())
        : Device(device), _rxQueue(_rxBuffer), _txQueue(_txBuffer), _writeTimeout(writeTimeout)
    {
    }

    // The driver calls back into this object, whose queues use its own buffers.
    Uart(const Uart&) = delete;
    Uart& operator=(const Uart&) = delete;
    Uart(Uart&&) = delete;
    Uart& operator=(Uart&&) = delete;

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

        rc = _work.Initialize();
        CHECK_RETURN_CODE(rc);

        rc = _work.Worker.Subscribe<&Uart::OnWork>(this);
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

    // Nothing more is taken from the UART while the receive queue is full. Over USB, and with hardware flow
    // control, the other end then waits until there's been a read. Without flow control it goes on sending,
    // and what the UART has no room for itself is lost.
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

    // An interrupt can't wait, so there it refuses what doesn't fit, whatever the write timeout.
    ReturnCode Write(Span<const uint8_t> data) override
    {
        if (_writeTimeout > TimeSpan::Zero() && !InterruptControl::IsIsr())
        {
            return Write(data, _writeTimeout);
        }

        auto rc = Initialize();
        CHECK_RETURN_CODE(rc);

        CriticalSection cs;

        // Room that appears while a write is waiting for it is that write's. Anything else queued then would
        // go out in the middle of its data.
        auto isRoomTaken = _roomWanted > 0 && !data.IsEmpty();
        rc = isRoomTaken ? ReturnCode::OutOfMemory : _txQueue.Enqueue(data);

        // Even when there was no room for this: after a driver error the interrupt is off with data still
        // queued, and this is what sends it.
        if (!_txQueue.IsEmpty())
        {
            uart_irq_tx_enable(GetDevice());
        }

        return rc;
    }

    // Waits for room in the queue rather than refusing what doesn't fit, so `data` can be longer than the
    // queue. `written` is how much of it was queued, and that much is sent even when the write fails.
    //
    // Timeout when the UART takes nothing for `timeout`, which can go unnoticed for up to twice that. So it
    // ends a write to a UART that's stuck, but not to a slow one, which can take far longer over all of
    // `data`. It's also Timeout when another write that waits is still going after that long.
    // TimeSpan::PositiveInfinity() waits as long as it takes, and TimeSpan::Zero() queues what fits. A driver
    // error ends the wait with that error.
    //
    // Nothing else lands in the middle of `data`: another write that waits goes after it, and one that
    // doesn't is refused until the last of it is queued.
    //
    // It sleeps, so it can't be called from an interrupt. A DataReceived handler can call it, but holds up
    // the rest of the system work queue meanwhile. InvalidState where it would have to wait on the thread
    // that the driver sends from, as nothing would make room: see UsbCdcAcm.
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
    virtual ReturnCode OnInitialize()
    {
        return ReturnCode::Success;
    }

    // Whether the driver sends from the current thread, rather than from an interrupt or another thread.
    virtual bool IsTransmitThread() const
    {
        return false;
    }

private:
    bool _initialized = false;
    Array<uint8_t, 512> _rxBuffer;
    Array<uint8_t, 512> _txBuffer;
    Queue<uint8_t> _rxQueue;
    bool _isReceivePaused = false;
    Queue<uint8_t> _txQueue;
    TimeSpan _writeTimeout;
    Work _work;

    // Held by the write that's waiting for room, so that the next one waits its turn.
    Mutex _waitingWrite;

    // How much room that write is to be woken for, which is 0 when none is waiting.
    uint32_t _roomWanted = 0;
    Semaphore _room;

    // The driver's error, for the write it wakes.
    ReturnCode _transmitError = ReturnCode::Success;


    // Queues `data` once no other write is waiting for room.
    ReturnCode WriteInTurn(Span<const uint8_t> data, TimeSpan timeout, uint32_t& written)
    {
        auto rc = _waitingWrite.Lock(timeout);
        CHECK_RETURN_CODE(rc);

        rc = QueueAsRoomAppears(data, timeout, written);

        {
            // However that ended, nothing is waiting for room now.
            CriticalSection cs;
            _roomWanted = 0;
        }

        (void) _waitingWrite.Unlock();

        return rc;
    }

    void OnInterrupt()
    {
        // Its result isn't used. From Zephyr 4.5 there is none, and where an earlier driver gives 0 the
        // checks below still say whether there's anything to read or send.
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

    // Takes no more from the driver than there's room for. The rest stays with it.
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

    // With no room it also turns the receive interrupt off, which would otherwise fire until there was some.
    // The next Read turns it back on. The transmit interrupt can still find data to read meanwhile.
    uint32_t GetReceiveRoom()
    {
        CriticalSection cs;

        if (_rxQueue.IsFull())
        {
            uart_irq_rx_disable(GetDevice());
            _isReceivePaused = true;
        }

        return _rxQueue.GetRoom();
    }

    // Hands the driver what it has room for, which can be a single byte. The rest stays queued for the
    // next interrupt.
    ReturnCode Transmit()
    {
        auto data = _txQueue.Peek();
        auto sent = data.IsEmpty() ? 0 : uart_fifo_fill(GetDevice(), data.GetData(), data.GetLength());

        // USB CDC ACM calls this from a thread, so without this a Write in an interrupt could queue more
        // after the queue was found empty, and then be left waiting with the transmit interrupt off.
        CriticalSection cs;

        if (sent < 0)
        {
            // Left on, the interrupt would fire forever. The next Write turns it back on.
            uart_irq_tx_disable(GetDevice());

            auto rc = ErrorConverter::Convert(sent);

            // No room is coming, so a write waiting for it would wait out its timeout, or for good.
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

        if (_roomWanted > 0 && _txQueue.GetRoom() >= _roomWanted)
        {
            _room.Release();
        }

        return rc;
    }

    // Queues `data` a piece at a time, each as soon as there's room for it. Called with _waitingWrite held.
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

            // The UART can have taken some already, and going round again for that would keep a caller with
            // no time to wait here for as long as it goes on.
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

            // A slow UART isn't a stuck one: only a wait in which it took nothing ends the write.
            if (rc != ReturnCode::Success && _txQueue.GetCount() == queued)
            {
                return rc;
            }
        }
    }

    // How much room to wake a write for when it has `left` still to queue. Waking it for each byte the UART
    // takes would cost a context switch a byte, and this leaves the UART half a queue to send meanwhile.
    constexpr uint32_t GetRoomWanted(uint32_t left) const
    {
        auto half = _txBuffer.GetLength() / 2;
        return left < half ? left : half;
    }

    ReturnCode OnWork()
    {
        return _rxQueue.GetCount() > 0 ? DataReceived.Invoke() : ReturnCode::Success;
    }

    static void OnInterrupt(const struct device *device, void *ctx)
    {
        auto uart = static_cast<Uart*>(ctx);
        uart->OnInterrupt();
    }
};

// #pragma GCC pop_options