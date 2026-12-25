#include <type_traits>
#include <zephyr/arch/posix/posix_soc_if.h>
#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/irq_offload.h>
#include <zephyr/kernel.h>
#include <zephyr/ztest.h>
#include "Array.h"
#include "ErrorConverter.h"
#include "Queue.h"
#include "Thread.h"
#include "TimeSpan.h"
#include "Uart.h"

namespace
{
    // As big as Uart's own transmit queue.
    constexpr uint32_t QueueLength = 512;

    using Data = Array<uint8_t, QueueLength>;

    // More than the queue holds, and not a whole number of queues.
    constexpr uint32_t LongLength = 3 * QueueLength + 37;

    using LongData = Array<uint8_t, LongLength>;

    // The most that's written before a test looks at what was sent.
    constexpr uint32_t MostSent = 4 * QueueLength;

    constexpr int64_t TickMilliseconds = 1000 / CONFIG_SYS_CLOCK_TICKS_PER_SEC;

    constexpr TimeSpan Ticks(int64_t count)
    {
        return TimeSpan::FromMilliseconds(count * TickMilliseconds);
    }

    // Longer than any write here takes on a UART that keeps taking.
    constexpr TimeSpan Patience = TimeSpan::FromSeconds(1);

    // A UART that keeps interrupting for as long as its transmit interrupt is on, or its receive interrupt is
    // with something received, as real ones do. It takes no more at a time than its FIFO has room for.
    class Wire
    {
    public:
        // What the FIFO has room for each time, and the error it gives instead when that's not 0.
        int Room = 1;
        int Error = 0;

        // The most that can be read from it at a time.
        uint32_t Received = 16;

        bool IsInterruptOn = false;
        bool IsReceiveInterruptOn = false;
        uart_irq_callback_user_data_t Callback = nullptr;
        void* Context = nullptr;

        // How often the transmit interrupt has been turned on, or left on.
        uint32_t Enables = 0;

        // Whether turning the transmit interrupt on interrupts at once, as a real UART with room does. With
        // interrupts locked, that's when they're unlocked.
        bool IsEager = false;

        Wire()
        {
            k_timer_init(&_timer, OnTick, nullptr);
            k_timer_user_data_set(&_timer, this);
        }

        static void ConnectInterrupt()
        {
            IRQ_CONNECT(InterruptLine, 0, OnLine, nullptr, 0);
            irq_enable(InterruptLine);
        }

        void Reset()
        {
            Stop();

            Room = 1;
            Error = 0;
            Received = 16;
            IsInterruptOn = false;
            IsReceiveInterruptOn = false;
            IsEager = false;
            Enables = 0;
            (void) _sent.Discard(_sent.GetCount());
            (void) _arrived.Discard(_arrived.GetCount());
        }

        // What the other end sends. It waits here until it's read, as with flow control.
        void Arrive(Span<const uint8_t> data)
        {
            zassert_equal(_arrived.Enqueue(data), ReturnCode::Success);
        }

        bool HasArrived() const
        {
            return !_arrived.IsEmpty();
        }

        int Read(Span<uint8_t> data)
        {
            // Zephyr doesn't say what a driver does then.
            zassert_false(data.IsEmpty(), "asked for nothing");

            uint32_t read = 0;
            zassert_equal(_arrived.Dequeue(data.Take(Received), read), ReturnCode::Success);
            return read;
        }

        int Fill(Span<const uint8_t> data)
        {
            if(Error != 0)
            {
                return Error;
            }

            auto taken = data.Take(Room);
            zassert_equal(_sent.Enqueue(taken), ReturnCode::Success, "more was sent than was written");

            return taken.GetLength();
        }

        void EnableTransmit()
        {
            IsInterruptOn = true;
            Enables++;

            if(IsEager)
            {
                _limit = 1;
                posix_sw_set_pending_IRQ(InterruptLine);
            }
        }

        // Interrupts until there's nothing to interrupt for, or `limit` times. Gives how many it took.
        uint32_t Run(uint32_t limit = 10000)
        {
            _limit = limit;
            irq_offload(OnInterrupt, this);
            return _count;
        }

        // Calls back from the caller's own thread, as USB CDC ACM does from its work queue: until the transmit
        // interrupt is off, or `limit` times.
        void Call(uint32_t limit)
        {
            _limit = limit;
            Interrupt();
        }

        // From now on it interrupts by itself, on every tick: until the transmit interrupt is off, or `limit`
        // times a tick. native_sim's clock only moves while every thread is asleep, so that's when they come.
        void Start(uint32_t limit)
        {
            _limit = limit;
            k_timer_start(&_timer, K_TICKS(1), K_TICKS(1));
        }

        void Stop()
        {
            k_timer_stop(&_timer);
        }

        // Sleeps until all that's queued has been sent, by a wire that interrupts or is called by itself.
        void Finish()
        {
            for(uint32_t tick = 0; IsInterruptOn && tick < 1000; tick++)
            {
                k_sleep(K_TICKS(1));
            }

            zassert_false(IsInterruptOn, "still sending");
        }

        // Whether all that was sent since this was last asked is `first`, followed by `second`.
        bool Sent(Span<const uint8_t> first, Span<const uint8_t> second = Span<const uint8_t>())
        {
            uint32_t count;
            zassert_equal(_sent.Dequeue(_taken, count), ReturnCode::Success);

            auto sent = _taken.Take(count);

            return first.SequenceEquals(sent.Take(first.GetLength())) &&
                second.SequenceEquals(sent.Skip(first.GetLength()));
        }

    private:
        // One that native_sim leaves free.
        static constexpr unsigned int InterruptLine = 5;

        Array<uint8_t, MostSent> _buffer;
        Array<uint8_t, MostSent> _taken;
        Queue<uint8_t> _sent{ _buffer };
        Array<uint8_t, MostSent> _arrivedBuffer;
        Queue<uint8_t> _arrived{ _arrivedBuffer };
        struct k_timer _timer;
        uint32_t _limit = 0;
        uint32_t _count = 0;

        void Interrupt();

        static void OnInterrupt(const void* context);
        static void OnLine(const void* context);
        static void OnTick(struct k_timer* timer);
    };

    Wire wire;

    int Fill(const struct device*, const uint8_t* data, int length)
    {
        return wire.Fill(Span<const uint8_t>(data, length));
    }

    int Read(const struct device*, uint8_t* data, const int length)
    {
        return wire.Read(Span<uint8_t>(data, length));
    }

    void EnableTransmit(const struct device*)
    {
        wire.EnableTransmit();
    }

    void DisableTransmit(const struct device*)
    {
        wire.IsInterruptOn = false;
    }

    int IsTransmitReady(const struct device*)
    {
        return wire.IsInterruptOn;
    }

    void EnableReceive(const struct device*)
    {
        wire.IsReceiveInterruptOn = true;
    }

    void DisableReceive(const struct device*)
    {
        wire.IsReceiveInterruptOn = false;
    }

    // Whether or not the receive interrupt is on, as the nRF and STM32 drivers have it.
    int IsReceiveReady(const struct device*)
    {
        return wire.HasArrived();
    }

    // An int before Zephyr 4.5, and nothing from then on.
    using UpdateResult = std::invoke_result_t<decltype(uart_driver_api::irq_update), const struct device*>;

    UpdateResult Update(const struct device*)
    {
        return static_cast<UpdateResult>(1);
    }

    void SetCallback(const struct device*, uart_irq_callback_user_data_t callback, void* context)
    {
        wire.Callback = callback;
        wire.Context = context;
    }

    DEVICE_API(uart, api) =
    {
        .fifo_fill = Fill,
        .fifo_read = Read,
        .irq_tx_enable = EnableTransmit,
        .irq_tx_disable = DisableTransmit,
        .irq_tx_ready = IsTransmitReady,
        .irq_rx_enable = EnableReceive,
        .irq_rx_disable = DisableReceive,
        .irq_rx_ready = IsReceiveReady,
        .irq_update = Update,
        .irq_callback_set = SetCallback,
    };

    DEVICE_DEFINE(wire, "wire", nullptr, nullptr, nullptr, nullptr, POST_KERNEL, CONFIG_SERIAL_INIT_PRIORITY,
        &api);

    void Wire::Interrupt()
    {
        for(_count = 0; _count < _limit; _count++)
        {
            if(!IsInterruptOn && !(IsReceiveInterruptOn && HasArrived()))
            {
                break;
            }

            Callback(DEVICE_GET(wire), Context);
        }
    }

    void Wire::OnInterrupt(const void* context)
    {
        static_cast<Wire*>(const_cast<void*>(context))->Interrupt();
    }

    void Wire::OnLine(const void*)
    {
        wire.Interrupt();
    }

    // The kernel calls this from its clock's interrupt.
    void Wire::OnTick(struct k_timer* timer)
    {
        static_cast<Wire*>(k_timer_user_data_get(timer))->Interrupt();
    }

    Data Numbered(uint8_t first)
    {
        Data data;

        for(auto& value : data)
        {
            value = first++;
        }

        return data;
    }

    // Values that repeat every 251, which no piece the size of the queue, or of half of it, is a multiple of:
    // one that's missing, or out of place, shows.
    const LongData& Long()
    {
        static const LongData data = []
        {
            LongData values;
            uint32_t index = 0;

            for(auto& value : values)
            {
                value = static_cast<uint8_t>(index++ % 251);
            }

            return values;
        }();

        return data;
    }

    // A write that waits, made by another thread while the test goes on.
    struct
    {
        Uart* Port = nullptr;
        Span<const uint8_t> Data;
        TimeSpan Timeout = TimeSpan::Zero();
        uint32_t Written = 0;
    } other;

    ReturnCode WriteOther()
    {
        return other.Port->Write(other.Data, other.Timeout, other.Written);
    }

    // Ahead of the test's own thread, so that it runs as soon as that one lets it.
    Thread<2048> otherThread(WriteOther, CONFIG_ZTEST_THREAD_PRIORITY - 1);

    // Returns once that write has queued what fits and is waiting for room, or has ended.
    void StartOther(Uart& port, Span<const uint8_t> data, TimeSpan timeout)
    {
        other.Port = &port;
        other.Data = data;
        other.Timeout = timeout;
        other.Written = 0;

        zassert_equal(otherThread.Start(), ReturnCode::Success);
        k_yield();
    }

    // Reads all there is each time it's told that data was received.
    struct Receiver
    {
        Uart& Port;
        LongData Data = {};
        uint32_t Length = 0;

        ReturnCode OnDataReceived()
        {
            uint32_t read = 0;
            auto rc = Port.Read(Data.Skip(Length), read);
            Length += read;
            return rc;
        }
    };

    // Stands in for a driver that calls back from a thread of its own on every tick, and not from an interrupt.
    bool isDriving = false;

    ReturnCode Drive()
    {
        while(isDriving)
        {
            wire.Call(4);
            k_sleep(K_TICKS(1));
        }

        return ReturnCode::Success;
    }

    Thread<2048> driver(Drive);

    void* SetUp()
    {
        Wire::ConnectInterrupt();
        return nullptr;
    }

    void Reset(void*)
    {
        wire.Reset();
    }

    // A test that failed can have left the other thread waiting for room, which ends by itself, and the driver
    // running.
    void CleanUp(void*)
    {
        wire.Stop();
        isDriving = false;

        (void) otherThread.Join();
        (void) driver.Join();
    }
}

ZTEST_SUITE(uart, nullptr, SetUp, Reset, CleanUp, nullptr);

ZTEST(uart, test_everything_written_is_sent_whatever_the_fifo_takes)
{
    Uart uart(DEVICE_GET(wire));
    const auto data = Numbered(1);

    for(int room : { 1, 2, 16, 31, 32, 33, 64, 1000 })
    {
        wire.Room = room;

        zassert_equal(uart.Write(data), ReturnCode::Success);
        wire.Run();

        zassert_true(wire.Sent(data), "sent something else with room for %d", room);
        zassert_false(wire.IsInterruptOn, "still interrupting with nothing left to send");
    }
}

ZTEST(uart, test_writes_go_out_in_order_as_the_queue_wraps)
{
    Uart uart(DEVICE_GET(wire));
    const auto data = Numbered(1);

    wire.Room = 7;

    // Never a whole number of writes to the queue's length, so they start and wrap at different places in it.
    for(uint32_t i = 0; i < 20; i++)
    {
        auto first = data.Skip(i).Take(300);
        auto second = data.Skip(i + 300).Take(100);

        zassert_equal(uart.Write(first), ReturnCode::Success);
        wire.Run(10);
        zassert_true(wire.IsInterruptOn);

        zassert_equal(uart.Write(second), ReturnCode::Success);
        wire.Run();

        zassert_true(wire.Sent(data.Skip(i).Take(400)), "sent something else");
    }
}

ZTEST(uart, test_nothing_is_lost_while_the_fifo_is_full)
{
    Uart uart(DEVICE_GET(wire));
    const auto data = Numbered(1);

    wire.Room = 0;
    zassert_equal(uart.Write(data), ReturnCode::Success);
    wire.Run(5);
    zassert_true(wire.IsInterruptOn, "gave up on a full FIFO");
    zassert_equal(uart.Write(data.Take(1)), ReturnCode::OutOfMemory);

    wire.Room = 16;
    wire.Run();
    zassert_true(wire.Sent(data), "sent something else");
}

ZTEST(uart, test_a_full_queue_is_sent_once_an_error_clears)
{
    Uart uart(DEVICE_GET(wire));
    const auto data = Numbered(1);

    wire.Room = 16;
    wire.Error = -ENOTSUP;
    zassert_equal(uart.Write(data), ReturnCode::Success);
    zassert_equal(wire.Run(), 1, "interrupted forever");

    // There's no room for this write, but it still gets what's queued going again.
    wire.Error = 0;
    zassert_equal(uart.Write(data.Take(1)), ReturnCode::OutOfMemory);
    wire.Run();
    zassert_true(wire.Sent(data), "sent something else");

    zassert_equal(uart.Write(data.Take(1)), ReturnCode::Success);
    wire.Run();
    zassert_true(wire.Sent(data.Take(1)), "sent something else");
}

ZTEST(uart, test_an_empty_write_leaves_the_interrupt_off)
{
    Uart uart(DEVICE_GET(wire));

    zassert_equal(uart.Write(Span<const uint8_t>()), ReturnCode::Success);
    zassert_false(wire.IsInterruptOn, "interrupting with nothing to send");
}

ZTEST(uart, test_an_error_stops_the_interrupt_and_the_next_write_tries_again)
{
    Uart uart(DEVICE_GET(wire));
    const auto data = Numbered(1);

    wire.Room = 16;
    wire.Error = -ENOTSUP;
    zassert_equal(uart.Write(data.Take(100)), ReturnCode::Success);
    zassert_equal(wire.Run(), 1, "interrupted forever");

    wire.Error = 0;
    zassert_equal(uart.Write(data.Skip(100).Take(50)), ReturnCode::Success);
    wire.Run();
    zassert_true(wire.Sent(data.Take(150)), "sent something else");
}

ZTEST(uart, test_a_write_that_waits_can_be_longer_than_the_queue)
{
    Uart uart(DEVICE_GET(wire));
    const auto& data = Long();

    for(int room : { 1, 16, 100, 1000 })
    {
        uint32_t written = 0;

        wire.Room = room;
        wire.Start(64);

        zassert_equal(uart.Write(data, Patience, written), ReturnCode::Success, "with room for %d", room);
        zassert_equal(written, data.GetLength());

        wire.Finish();
        wire.Stop();

        zassert_true(wire.Sent(data), "sent something else with room for %d", room);
    }
}

ZTEST(uart, test_a_write_that_waits_does_not_wait_for_room_it_has)
{
    Uart uart(DEVICE_GET(wire));
    const auto data = Numbered(1);
    uint32_t written = 0;

    auto start = k_uptime_get();

    zassert_equal(uart.Write(data.Take(500), Patience, written), ReturnCode::Success);
    zassert_equal(written, 500);

    zassert_equal(uart.Write(Span<const uint8_t>(), Patience, written), ReturnCode::Success);
    zassert_equal(written, 0);

    // With no time to wait it takes what fits, and says how much that was.
    zassert_equal(uart.Write(data.Take(20), TimeSpan::Zero(), written), ReturnCode::Timeout);
    zassert_equal(written, QueueLength - 500);

    zassert_equal(k_uptime_get(), start, "waited");

    wire.Room = 1000;
    wire.Run();
    zassert_true(wire.Sent(data.Take(500), data.Take(QueueLength - 500)), "sent something else");
}

// However fast the UART makes room, a write with no time to wait doesn't stay to fill it.
ZTEST(uart, test_a_write_with_no_time_to_wait_goes_through_the_data_once)
{
    Uart uart(DEVICE_GET(wire));
    const auto& data = Long();
    uint32_t written = 0;

    wire.IsEager = true;

    zassert_equal(uart.Write(data, TimeSpan::Zero(), written), ReturnCode::Timeout);
    zassert_equal(written, QueueLength, "wrote %u", written);
    zassert_equal(wire.Enables, 1, "ran %u times", wire.Enables);

    wire.Room = 1000;
    wire.Run();
    zassert_true(wire.Sent(data.Take(written)), "sent something else");
}

ZTEST(uart, test_a_write_that_waits_gives_up_on_a_uart_that_takes_nothing)
{
    Uart uart(DEVICE_GET(wire));
    const auto& data = Long();
    uint32_t written = 0;

    // A FIFO that stays full, as with flow control and nothing listening.
    wire.Room = 0;
    wire.Start(4);

    auto start = k_uptime_get();
    zassert_equal(uart.Write(data, Ticks(5), written), ReturnCode::Timeout);
    auto waited = k_uptime_get() - start;

    zassert_equal(written, QueueLength);
    zassert_between_inclusive(waited, 5 * TickMilliseconds, 6 * TickMilliseconds);

    // With that write over, room in the queue is any write's to take. The part that was queued still goes.
    wire.Stop();
    wire.Room = 16;
    wire.Run(1);
    zassert_equal(uart.Write(data.Take(8)), ReturnCode::Success, "still refusing writes that don't wait");

    wire.Run();
    zassert_true(wire.Sent(data.Take(QueueLength), data.Take(8)), "sent something else");
}

ZTEST(uart, test_a_write_that_waits_outlasts_its_timeout_on_a_slow_uart)
{
    Uart uart(DEVICE_GET(wire));
    const auto data = Numbered(1);
    const auto rest = data.Take(40);

    // A byte a tick, so room for the 40 that don't fit takes 40 ticks: many times the timeout.
    wire.Room = 1;
    wire.Start(1);

    zassert_equal(uart.Write(data), ReturnCode::Success);

    auto start = k_uptime_get();
    zassert_equal(uart.Write(rest, Ticks(3)), ReturnCode::Success);
    auto waited = k_uptime_get() - start;

    zassert_between_inclusive(waited, 40 * TickMilliseconds, 42 * TickMilliseconds);

    wire.Stop();
    wire.Room = 1000;
    wire.Run();
    zassert_true(wire.Sent(data, rest), "sent something else");
}

ZTEST(uart, test_a_write_that_waits_is_not_woken_for_every_byte)
{
    Uart uart(DEVICE_GET(wire));
    const auto data = Long().Take(QueueLength + 300);

    wire.Room = 1;
    wire.Start(1);

    auto start = k_uptime_get();
    zassert_equal(uart.Write(data, TimeSpan::PositiveInfinity()), ReturnCode::Success);
    auto waited = k_uptime_get() - start;

    // It turns the transmit interrupt on each time it runs: once to start with, once woken with room for half a
    // queue, and once more with room for the 44 bytes left then.
    zassert_equal(wire.Enables, 3, "ran %u times", wire.Enables);

    // That last time as soon as the 44 fit, which is when 300 bytes have gone.
    zassert_between_inclusive(waited, 300 * TickMilliseconds, 302 * TickMilliseconds);

    wire.Stop();
    wire.Room = 1000;
    wire.Run();
    zassert_true(wire.Sent(data), "sent something else");
}

ZTEST(uart, test_a_driver_error_ends_a_write_that_waits_without_a_timeout)
{
    Uart uart(DEVICE_GET(wire));
    const auto& data = Long();
    uint32_t written = 0;

    wire.Room = 16;
    wire.Error = -EIO;
    wire.Start(4);

    zassert_equal(uart.Write(data, TimeSpan::PositiveInfinity(), written), ReturnCode::IoError);
    zassert_equal(written, QueueLength);
    zassert_false(wire.IsInterruptOn, "interrupting forever");

    // The rest can follow once the error clears.
    wire.Error = 0;
    zassert_equal(uart.Write(data.Skip(written), Patience), ReturnCode::Success);
    wire.Finish();
    zassert_true(wire.Sent(data), "sent something else");
}

ZTEST(uart, test_a_write_that_does_not_wait_cannot_land_inside_one_that_does)
{
    // Not on the stack, which a failed test leaves with the other thread still using this.
    static Uart uart(DEVICE_GET(wire));
    const auto& data = Long();

    StartOther(uart, data, Patience);

    // Room for this, though not yet enough to wake the other write for.
    wire.Room = 16;
    wire.Run(2);
    zassert_equal(uart.Write(data.Take(8)), ReturnCode::OutOfMemory);

    // With nothing to land there, an empty write is as good as ever.
    zassert_equal(uart.Write(Span<const uint8_t>()), ReturnCode::Success);

    wire.Start(64);
    zassert_equal(otherThread.Join(), ReturnCode::Success);
    zassert_equal(other.Written, data.GetLength());

    wire.Finish();
    zassert_true(wire.Sent(data), "sent something else");

    zassert_equal(uart.Write(data.Take(8)), ReturnCode::Success, "still refusing writes that don't wait");
}

ZTEST(uart, test_writes_that_wait_go_out_one_after_the_other)
{
    static Uart uart(DEVICE_GET(wire));
    const auto& first = Long();
    const auto numbered = Numbered(100);
    const auto second = numbered.Take(100);

    StartOther(uart, first, Patience);

    // The room this makes is in the middle of the first write.
    wire.Room = 16;
    wire.Run(2);
    wire.Start(4);

    zassert_equal(uart.Write(second, Patience), ReturnCode::Success);
    zassert_equal(otherThread.Join(), ReturnCode::Success);

    wire.Finish();
    zassert_true(wire.Sent(first, second), "sent something else");
}

ZTEST(uart, test_a_write_gives_up_on_another_that_is_still_waiting)
{
    static Uart uart(DEVICE_GET(wire));
    const auto& first = Long();
    const auto numbered = Numbered(100);
    const auto second = numbered.Take(100);
    uint32_t written = 1;

    wire.Room = 0;
    StartOther(uart, first, Ticks(20));

    auto start = k_uptime_get();
    zassert_equal(uart.Write(second, Ticks(5), written), ReturnCode::Timeout);
    auto waited = k_uptime_get() - start;

    zassert_equal(written, 0);
    zassert_between_inclusive(waited, 5 * TickMilliseconds, 6 * TickMilliseconds);

    zassert_equal(otherThread.Join(), ReturnCode::Timeout);
    zassert_equal(other.Written, QueueLength);

    wire.Room = 1000;
    wire.Run();
    zassert_true(wire.Sent(first.Take(QueueLength)), "sent something else");
}

// USB CDC ACM is such a driver.
ZTEST(uart, test_a_write_that_waits_is_woken_by_a_driver_that_calls_back_from_a_thread)
{
    static Uart uart(DEVICE_GET(wire));
    const auto& data = Long();
    uint32_t written = 0;

    wire.Room = 64;
    isDriving = true;
    zassert_equal(driver.Start(), ReturnCode::Success);

    zassert_equal(uart.Write(data, Patience, written), ReturnCode::Success);
    zassert_equal(written, data.GetLength());
    wire.Finish();

    isDriving = false;
    zassert_equal(driver.Join(), ReturnCode::Success);
    zassert_true(wire.Sent(data), "sent something else");
}

// A UART that sends on the thread `Sender`, as USB CDC ACM can on the system work queue.
class UartOnThread : public Uart
{
public:
    using Uart::Uart;

    k_tid_t Sender = nullptr;

protected:
    bool IsTransmitThread() const override
    {
        return k_current_get() == Sender;
    }
};

ZTEST(uart, test_a_write_does_not_wait_on_the_thread_that_sends)
{
    static UartOnThread uart(DEVICE_GET(wire));
    const auto data = Long().Take(1000);
    uint32_t written = 0;

    uart.Sender = k_current_get();
    auto start = k_uptime_get();

    // Not even for good, which is how long it would take.
    zassert_equal(uart.Write(data.Take(500), TimeSpan::PositiveInfinity(), written), ReturnCode::Success);
    zassert_equal(uart.Write(data.Skip(500), TimeSpan::PositiveInfinity(), written), ReturnCode::InvalidState);
    zassert_equal(written, QueueLength - 500);
    zassert_equal(uart.Write(data, TimeSpan::Zero()), ReturnCode::Timeout);

    // Nor for another thread's write, which is itself waiting for this one to send.
    StartOther(uart, data, Patience);
    zassert_equal(uart.Write(data, TimeSpan::PositiveInfinity(), written), ReturnCode::InvalidState);
    zassert_equal(written, 0);

    zassert_equal(k_uptime_get(), start, "waited");

    // Another thread can wait.
    wire.Room = 64;
    wire.Start(64);
    zassert_equal(otherThread.Join(), ReturnCode::Success);
    wire.Finish();
    zassert_true(wire.Sent(data.Take(QueueLength), data), "sent something else");
}

// Through an OutputStream, as code that doesn't know it's a UART writes.
ZTEST(uart, test_with_a_write_timeout_every_write_waits)
{
    Uart uart(DEVICE_GET(wire), Patience);
    OutputStream& stream = uart;
    const auto& data = Long();

    wire.Room = 16;
    wire.Start(4);

    zassert_equal(stream.Write(data), ReturnCode::Success);
    wire.Finish();
    zassert_true(wire.Sent(data), "sent something else");
}

ZTEST(uart, test_a_write_timeout_ends_a_write_to_a_uart_that_takes_nothing)
{
    Uart uart(DEVICE_GET(wire), Ticks(5));
    const auto& data = Long();

    wire.Room = 0;

    auto start = k_uptime_get();
    zassert_equal(uart.Write(data), ReturnCode::Timeout);
    zassert_between_inclusive(k_uptime_get() - start, 5 * TickMilliseconds, 6 * TickMilliseconds);

    wire.Room = 1000;
    wire.Run();
    zassert_true(wire.Sent(data.Take(QueueLength)), "sent something else");
}

ZTEST(uart, test_with_a_write_timeout_an_interrupt_still_does_not_wait)
{
    struct Written
    {
        Uart& Port;
        ReturnCode Fits;
        ReturnCode Refused;
    };

    Uart uart(DEVICE_GET(wire), Patience);
    Written written = { uart, ReturnCode::NotImplemented, ReturnCode::NotImplemented };

    irq_offload([](const void* context)
    {
        auto& result = *static_cast<Written*>(const_cast<void*>(context));
        result.Fits = result.Port.Write(Long().Take(500));
        result.Refused = result.Port.Write(Long().Take(20));
    }, &written);

    zassert_equal(written.Fits, ReturnCode::Success);
    zassert_equal(written.Refused, ReturnCode::OutOfMemory);

    wire.Room = 1000;
    wire.Run();
    zassert_true(wire.Sent(Long().Take(500)), "sent something else");
}

ZTEST(uart, test_nothing_received_is_lost_while_the_queue_is_full)
{
    Uart uart(DEVICE_GET(wire));
    const auto& data = Long();
    LongData received = {};
    uint32_t length = 0;

    zassert_equal(uart.Initialize(), ReturnCode::Success);
    wire.Arrive(data);

    // Read in pieces that leave the queue with less and with more room than the UART has to give at a time.
    for(uint32_t piece : { 1, 5, 16, 63, 64, 65, 300, 512, 512, 512 })
    {
        zassert_true(wire.Run() < 10000, "interrupted forever");
        zassert_equal(uart.GetAvailable(), MIN(QueueLength, data.GetLength() - length));

        uint32_t read = 0;
        zassert_equal(uart.Read(received.Skip(length).Take(piece), read), ReturnCode::Success);
        length += read;
    }

    zassert_equal(length, data.GetLength());
    zassert_true(received.SequenceEquals(data), "received something else");
}

ZTEST(uart, test_a_read_can_be_longer_than_the_queue)
{
    Uart uart(DEVICE_GET(wire));
    const auto& data = Long();

    zassert_equal(uart.Initialize(), ReturnCode::Success);

    for(uint32_t received : { 1, 16, 100 })
    {
        LongData read = {};

        // Enough each time to fill the queue before the reader is back.
        wire.Received = received;
        wire.Arrive(data);
        wire.Start(1000);

        zassert_equal(uart.Read(read, Patience), ReturnCode::Success, "with %u at a time", received);
        zassert_true(read.SequenceEquals(data), "received something else with %u at a time", received);

        wire.Stop();
    }
}

ZTEST(uart, test_a_handler_gets_everything_however_fast_it_arrives)
{
    static Uart uart(DEVICE_GET(wire));
    static Receiver receiver = { uart };
    const auto& data = Long();

    zassert_equal(uart.DataReceived.Subscribe<&Receiver::OnDataReceived>(&receiver), ReturnCode::Success);
    zassert_equal(uart.Initialize(), ReturnCode::Success);

    wire.Arrive(data);
    wire.Start(1000);
    k_msleep(10 * TickMilliseconds);

    zassert_equal(receiver.Length, data.GetLength());
    zassert_true(receiver.Data.SequenceEquals(data), "received something else");
}

// The transmit interrupt goes on with the receive one off, and finds that there's data to read.
ZTEST(uart, test_sending_goes_on_while_the_receive_queue_is_full)
{
    Uart uart(DEVICE_GET(wire));
    const auto& data = Long();
    LongData received = {};

    zassert_equal(uart.Initialize(), ReturnCode::Success);
    wire.Arrive(data);
    wire.Run();
    zassert_false(wire.IsReceiveInterruptOn);

    zassert_equal(uart.Write(data.Take(100)), ReturnCode::Success);
    zassert_equal(wire.Run(), 100);
    zassert_true(wire.Sent(data.Take(100)), "sent something else");

    wire.Start(1000);
    zassert_equal(uart.Read(received, Patience), ReturnCode::Success);
    zassert_true(received.SequenceEquals(data), "received something else");
}
