#include <zephyr/device.h>
#include <zephyr/drivers/spi.h>
#include <zephyr/kernel.h>
#include <zephyr/ztest.h>
#include "Array.h"
#include "SpiDevice.h"
#include "TimeHelper.h"
#include "Work.h"
#include "WorkQueue.h"

using namespace ZCore;

namespace
{
    constexpr uint32_t Length = 4;
    constexpr TimeSpan Duration = TimeSpan::FromMilliseconds(5);
    constexpr TimeSpan Patience = TimeSpan::FromMilliseconds(50);

    using Data = Array<uint8_t, Length>;

    enum class Completion
    {
        InInterrupt,
        InThread,
        BeforeReturning
    };

    // As Zephyr's own drivers do, it runs one transfer at a time and keeps the descriptors it's given, not copies.
    class Loopback
    {
    public:
        int StartResult = 0;
        int CompletionResult = 0;
        Completion CompletesIn = Completion::InInterrupt;

        ReturnCode Initialize()
        {
            k_sem_init(&_bus, 1, 1);
            k_timer_init(&_timer, OnTimer, nullptr);
            k_timer_user_data_set(&_timer, this);

            auto rc = _work.Worker.Subscribe<&Loopback::Complete>(this);
            CHECK_RETURN_CODE(rc);

            return _queue.Start();
        }

        int Start(const struct device* device, const struct spi_buf_set* tx, const struct spi_buf_set* rx,
            spi_callback_t callback, void* data)
        {
            k_sem_take(&_bus, K_FOREVER);

            if(StartResult < 0)
            {
                k_sem_give(&_bus);
                return StartResult;
            }

            _device = device;
            _tx = tx;
            _rx = rx;
            _callback = callback;
            _data = data;

            if(CompletesIn == Completion::BeforeReturning)
            {
                (void) Complete();
                return CompletionResult;
            }

            k_timer_start(&_timer, TimeHelper::ToTimeout(Duration), K_NO_WAIT);

            return 0;
        }

    private:
        // Below the tests' own priority, so a test goes on before the driver's call to complete its task has returned.
        WorkQueue<4096> _queue;
        Work _work{ &_queue };
        struct k_sem _bus;
        struct k_timer _timer;
        const struct device* _device;
        const struct spi_buf_set* _tx;
        const struct spi_buf_set* _rx;
        spi_callback_t _callback;
        void* _data;

        static void OnTimer(struct k_timer* timer)
        {
            auto loopback = static_cast<Loopback*>(k_timer_user_data_get(timer));

            if(loopback->CompletesIn == Completion::InThread)
            {
                (void) loopback->_work.Run();
                return;
            }

            (void) loopback->Complete();
        }

        ReturnCode Complete()
        {
            auto tx = _tx->buffers;
            auto rx = _rx->buffers;
            Span<const uint8_t> sent(static_cast<const uint8_t*>(tx->buf), tx->len);
            Span<uint8_t> received(static_cast<uint8_t*>(rx->buf), rx->len);

            auto rc = sent.CopyTo(received);

            if(CompletionResult == 0 && rc != ReturnCode::Success)
            {
                CompletionResult = -EINVAL;
            }

            _callback(_device, CompletionResult, _data);
            k_sem_give(&_bus);

            return ReturnCode::Success;
        }
    };

    Loopback loopback;

    int Transceive(const struct device*, const struct spi_config*, const struct spi_buf_set*,
        const struct spi_buf_set*)
    {
        return -ENOTSUP;
    }

    int TransceiveAsync(const struct device* device, const struct spi_config*, const struct spi_buf_set* tx,
        const struct spi_buf_set* rx, spi_callback_t callback, void* data)
    {
        return loopback.Start(device, tx, rx, callback, data);
    }

    int Release(const struct device*, const struct spi_config*)
    {
        return 0;
    }

    DEVICE_API(spi, api) =
    {
        .transceive = Transceive,
        .transceive_async = TransceiveAsync,
        .release = Release,
    };

    DEVICE_DEFINE(loopback, "loopback", nullptr, nullptr, nullptr, nullptr, POST_KERNEL,
        CONFIG_SPI_INIT_PRIORITY, &api);

    // As a driver leaves it that has no asynchronous transfers.
    DEVICE_API(spi, synchronousApi) =
    {
        .transceive = Transceive,
        .release = Release,
    };

    DEVICE_DEFINE(synchronous, "synchronous", nullptr, nullptr, nullptr, nullptr, POST_KERNEL,
        CONFIG_SPI_INIT_PRIORITY, &synchronousApi);

    SpiDevice CreateDevice()
    {
        return SpiDevice(spi_dt_spec{ .bus = DEVICE_GET(loopback), .config = {} });
    }

    // Not when Zephyr initializes the device, which is before `loopback` is constructed.
    void* SetUp()
    {
        zassert_equal(loopback.Initialize(), ReturnCode::Success);
        return nullptr;
    }

    void Reset(void*)
    {
        loopback.StartResult = 0;
        loopback.CompletionResult = 0;
        loopback.CompletesIn = Completion::InInterrupt;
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

    // Out of line, so that everything local to the call has gone by the time it returns.
    [[gnu::noinline]] Task Start(SpiDevice& device, const Data& sent, Data& received)
    {
        return device.TransferAsync(sent, received);
    }

    [[gnu::noinline]] void OverwriteStack()
    {
        // Volatile, so the stores aren't dropped.
        volatile uint8_t scratch[1024];

        for(auto& value : scratch)
        {
            value = 0xA5;
        }
    }
}

ZTEST_SUITE(spi_device, nullptr, SetUp, Reset, nullptr, nullptr);

ZTEST(spi_device, test_a_transfer_completes_its_task)
{
    auto device = CreateDevice();
    const auto sent = Numbered(1);
    Data received;

    auto task = Start(device, sent, received);
    OverwriteStack();
    zassert_false(task.IsComplete(), "complete before the transfer is");

    zassert_equal(task.Await(), ReturnCode::Success);
    zassert_true(task.IsComplete());
    zassert_true(received.SequenceEquals(sent), "received something else");
}

ZTEST(spi_device, test_a_task_can_be_polled)
{
    auto device = CreateDevice();
    const auto sent = Numbered(1);
    Data received;

    auto task = Start(device, sent, received);

    k_sleep(TimeHelper::ToTimeout(Patience));
    zassert_true(task.IsComplete());
    zassert_equal(task.Await(), ReturnCode::Success);
    zassert_true(received.SequenceEquals(sent), "received something else");
}

ZTEST(spi_device, test_a_failed_transfer_gives_its_error)
{
    auto device = CreateDevice();
    const auto sent = Numbered(1);
    Data received;

    loopback.CompletionResult = -ENOMEM;
    zassert_equal(Start(device, sent, received).Await(), ReturnCode::OutOfMemory);
}

ZTEST(spi_device, test_transfers_complete_before_the_call_returns)
{
    auto device = CreateDevice();
    const auto sent = Numbered(1);
    Data received;

    loopback.CompletesIn = Completion::BeforeReturning;

    for(uint32_t i = 0; i <= SpiDevice::MaxTransfers; i++)
    {
        received.Fill(0);

        auto task = Start(device, sent, received);
        zassert_true(task.IsComplete());
        zassert_equal(task.Await(), ReturnCode::Success);
        zassert_true(received.SequenceEquals(sent), "received something else");
    }

    loopback.CompletionResult = -ENOMEM;

    for(uint32_t i = 0; i <= SpiDevice::MaxTransfers; i++)
    {
        zassert_equal(Start(device, sent, received).Await(), ReturnCode::OutOfMemory);
    }

    loopback.CompletionResult = 0;
    zassert_equal(Start(device, sent, received).Await(), ReturnCode::Success);
}

ZTEST(spi_device, test_transfers_complete_in_a_lower_priority_thread)
{
    auto device = CreateDevice();

    loopback.CompletesIn = Completion::InThread;

    for(uint32_t i = 0; i <= SpiDevice::MaxTransfers; i++)
    {
        const auto sent = Numbered(i);
        Data received;

        zassert_equal(Start(device, sent, received).Await(), ReturnCode::Success);
        zassert_true(received.SequenceEquals(sent), "received something else");
    }

    // The device has to outlast the driver's last call.
    k_sleep(TimeHelper::ToTimeout(Patience));
}

ZTEST(spi_device, test_transfers_the_driver_refuses_dont_use_up_the_device)
{
    auto device = CreateDevice();
    const auto sent = Numbered(1);
    Data received;

    loopback.StartResult = -ENOTSUP;

    for(uint32_t i = 0; i <= SpiDevice::MaxTransfers; i++)
    {
        zassert_equal(Start(device, sent, received).Await(), ReturnCode::NotSupported);
    }

    loopback.StartResult = 0;
    zassert_equal(Start(device, sent, received).Await(), ReturnCode::Success);
    zassert_true(received.SequenceEquals(sent), "received something else");
}

ZTEST(spi_device, test_a_transfer_outlasts_its_dropped_task)
{
    auto device = CreateDevice();
    const auto first = Numbered(1);
    const auto second = Numbered(5);
    Data firstReceived;
    Data secondReceived;

    // Each pair's second call waits for the bus with the first in progress.
    for(uint32_t i = 0; i < SpiDevice::MaxTransfers; i++)
    {
        firstReceived.Fill(0);
        secondReceived.Fill(0);

        Start(device, first, firstReceived);
        auto task = Start(device, second, secondReceived);

        zassert_true(firstReceived.SequenceEquals(first), "the dropped task's transfer changed");
        zassert_false(task.IsComplete(), "completed by another transfer");

        zassert_equal(task.Await(), ReturnCode::Success);
        zassert_true(secondReceived.SequenceEquals(second), "received something else");
    }
}

ZTEST(spi_device, test_tasks_still_held_limit_the_transfers)
{
    auto device = CreateDevice();
    const auto sent = Numbered(1);
    Data received;

    {
        Array<Task, SpiDevice::MaxTransfers> tasks;

        for(auto& task : tasks)
        {
            task = Start(device, sent, received);
            zassert_equal(task.Await(), ReturnCode::Success);
        }

        zassert_equal(Start(device, sent, received).Await(), ReturnCode::OutOfMemory);
    }

    zassert_equal(Start(device, sent, received).Await(), ReturnCode::Success);
}

ZTEST(spi_device, test_a_copy_has_transfers_of_its_own)
{
    auto device = CreateDevice();
    const auto sent = Numbered(1);
    Data received;
    Data copyReceived;

    auto task = Start(device, sent, received);

    auto copy = device;
    zassert_equal(Start(copy, sent, copyReceived).Await(), ReturnCode::Success);
    zassert_true(copyReceived.SequenceEquals(sent), "the copy received something else");

    zassert_equal(task.Await(), ReturnCode::Success);
    zassert_true(received.SequenceEquals(sent), "received something else");
}

ZTEST(spi_device, test_a_driver_with_no_asynchronous_transfers_is_not_supported)
{
    SpiDevice device(spi_dt_spec{ .bus = DEVICE_GET(synchronous), .config = {} });
    const auto sent = Numbered(1);
    Data received;

    // More than it has transfers for, as none is used up.
    for(uint32_t i = 0; i <= SpiDevice::MaxTransfers; i++)
    {
        zassert_equal(Start(device, sent, received).Await(), ReturnCode::NotSupported);
    }
}
