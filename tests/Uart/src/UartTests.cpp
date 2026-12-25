#include <type_traits>
#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/irq_offload.h>
#include <zephyr/kernel.h>
#include <zephyr/ztest.h>
#include "Array.h"
#include "ErrorConverter.h"
#include "Queue.h"
#include "Uart.h"

namespace
{
    // As big as Uart's own transmit queue.
    constexpr uint32_t QueueLength = 512;

    using Data = Array<uint8_t, QueueLength>;

    // A UART that keeps interrupting for as long as its transmit interrupt is on, as real ones do, and takes
    // no more at a time than its FIFO has room for.
    class Wire
    {
    public:
        // What the FIFO has room for each time, and the error it gives instead when that's not 0.
        int Room = 1;
        int Error = 0;

        bool IsInterruptOn = false;
        uart_irq_callback_user_data_t Callback = nullptr;
        void* Context = nullptr;

        void Reset()
        {
            Room = 1;
            Error = 0;
            (void) _sent.Discard(_sent.GetCount());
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

        // Interrupts until the transmit interrupt is off, or `limit` times. Gives how many it took.
        uint32_t Run(uint32_t limit = 10000)
        {
            _limit = limit;
            _count = 0;
            irq_offload(OnInterrupt, this);
            return _count;
        }

        bool Sent(Span<const uint8_t> expected)
        {
            Array<uint8_t, 2 * QueueLength> sent;
            uint32_t count;
            zassert_equal(_sent.Dequeue(sent, count), ReturnCode::Success);
            return expected.SequenceEquals(sent.Take(count));
        }

    private:
        Array<uint8_t, 2 * QueueLength> _buffer;
        Queue<uint8_t> _sent{ _buffer };
        uint32_t _limit = 0;
        uint32_t _count = 0;

        static void OnInterrupt(const void* context);
    };

    Wire wire;

    int Fill(const struct device*, const uint8_t* data, int length)
    {
        return wire.Fill(Span<const uint8_t>(data, length));
    }

    int Read(const struct device*, uint8_t*, const int)
    {
        return 0;
    }

    void EnableTransmit(const struct device*)
    {
        wire.IsInterruptOn = true;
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
    }

    int IsReceiveReady(const struct device*)
    {
        return 0;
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
        .irq_rx_ready = IsReceiveReady,
        .irq_update = Update,
        .irq_callback_set = SetCallback,
    };

    DEVICE_DEFINE(wire, "wire", nullptr, nullptr, nullptr, nullptr, POST_KERNEL, CONFIG_SERIAL_INIT_PRIORITY,
        &api);

    void Wire::OnInterrupt(const void* context)
    {
        auto self = static_cast<Wire*>(const_cast<void*>(context));

        while(self->IsInterruptOn && self->_count < self->_limit)
        {
            self->_count++;
            self->Callback(DEVICE_GET(wire), self->Context);
        }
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

    void Reset(void*)
    {
        wire.Reset();
    }
}

ZTEST_SUITE(uart, nullptr, nullptr, Reset, nullptr, nullptr);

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
