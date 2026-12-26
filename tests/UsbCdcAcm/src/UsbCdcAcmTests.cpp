#include <type_traits>
#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/kernel.h>
#include <zephyr/ztest.h>
#include "Array.h"
#include "ErrorConverter.h"
#include "TimeSpan.h"
#include "UsbCdcAcm.h"
#include "Work.h"

// Zephyr's own driver, sending from the system work queue by default. Even with no host it takes 64 bytes.
#if defined(CONFIG_USBD_CDC_ACM_WORKQUEUE)
#error "This needs the driver to share the system work queue"
#endif

using namespace ZCore;

namespace
{
    // As big as UsbCdcAcm's own transmit queue, unless it's given another size.
    constexpr uint32_t QueueLength = 512;

    // More than the queue holds.
    const Array<uint8_t, QueueLength + 50> data = {};

    UsbCdcAcm serial(DEVICE_DT_GET(DT_NODELABEL(serial)), TimeSpan::FromSeconds(1));

    struct Handler
    {
        ReturnCode Result = ReturnCode::NotImplemented;
        uint32_t Written = 0;

        ReturnCode NextResult = ReturnCode::NotImplemented;

        ReturnCode OnWork()
        {
            Result = serial.Write(data, TimeSpan::PositiveInfinity(), Written);
            NextResult = serial.Write(data);
            return ReturnCode::Success;
        }
    };

    // What Zephyr 4.5's driver does while the bus is suspended. With its buffer full it says it has room, takes nothing,
    // and calls back again at once from the system work queue.
    class SuspendedPort
    {
    public:
        bool IsSuspended = true;
        uint32_t Calls = 0;
        uint32_t Taken = 0;

        SuspendedPort()
        {
            k_work_init(&_work, OnWork);
        }

        void SetCallback(uart_irq_callback_user_data_t callback, void* context)
        {
            _callback = callback;
            _context = context;
        }

        void Enable()
        {
            _isOn = true;
            k_work_submit(&_work);
        }

        void Disable()
        {
            _isOn = false;
        }

        bool IsReady() const
        {
            return _isOn;
        }

        int Fill(int length)
        {
            auto taken = IsSuspended ? 0 : length;
            Taken += taken;
            return taken;
        }

    private:
        // Or the test would never end if nothing else stopped it.
        static constexpr uint32_t MostCalls = 10000;

        bool _isOn = false;
        uart_irq_callback_user_data_t _callback = nullptr;
        void* _context = nullptr;
        struct k_work _work;

        static void OnWork(struct k_work* work);
    };

    SuspendedPort suspended;

    int Fill(const struct device*, const uint8_t*, int length)
    {
        return suspended.Fill(length);
    }

    void EnableTransmit(const struct device*)
    {
        suspended.Enable();
    }

    void DisableTransmit(const struct device*)
    {
        suspended.Disable();
    }

    int IsTransmitReady(const struct device*)
    {
        return suspended.IsReady();
    }

    void IgnoreReceive(const struct device*)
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
        suspended.SetCallback(callback, context);
    }

    DEVICE_API(uart, api) =
    {
        .fifo_fill = Fill,
        .irq_tx_enable = EnableTransmit,
        .irq_tx_disable = DisableTransmit,
        .irq_tx_ready = IsTransmitReady,
        .irq_rx_enable = IgnoreReceive,
        .irq_rx_disable = IgnoreReceive,
        .irq_rx_ready = IsReceiveReady,
        .irq_update = Update,
        .irq_callback_set = SetCallback,
    };

    DEVICE_DEFINE(suspended, "suspended", nullptr, nullptr, nullptr, nullptr, POST_KERNEL,
        CONFIG_SERIAL_INIT_PRIORITY, &api);

    void SuspendedPort::OnWork(struct k_work*)
    {
        if(suspended._callback == nullptr)
        {
            return;
        }

        suspended.Calls++;
        suspended._callback(DEVICE_GET(suspended), suspended._context);

        if(suspended._isOn && suspended.Calls < MostCalls)
        {
            k_work_submit(&suspended._work);
        }
    }

    void Reset(void*)
    {
        suspended.IsSuspended = true;
        suspended.Calls = 0;
        suspended.Taken = 0;
    }
}

ZTEST_SUITE(usb_cdc_acm, nullptr, nullptr, Reset, nullptr, nullptr);

ZTEST(usb_cdc_acm, test_a_write_does_not_wait_on_the_work_queue_the_driver_sends_from)
{
    static Handler handler;
    static Work work;

    zassert_equal(work.Worker.Subscribe<&Handler::OnWork>(&handler), ReturnCode::Success);
    zassert_equal(work.Run(), ReturnCode::Success);

    // Lets the work queue's thread run, which this one is ahead of.
    k_msleep(100);

    zassert_equal(handler.Result, ReturnCode::InvalidState);
    zassert_equal(handler.Written, QueueLength);
    zassert_equal(handler.NextResult, ReturnCode::InvalidState);

    zassert_equal(serial.Write(data.Skip(handler.Written), TimeSpan::FromSeconds(1)), ReturnCode::Success);
}

ZTEST(usb_cdc_acm, test_a_driver_that_takes_nothing_is_not_asked_without_a_break)
{
    UsbCdcAcm port(DEVICE_GET(suspended));

    zassert_equal(port.Write(data.Take(100)), ReturnCode::Success);
    k_msleep(1000);
    zassert_between_inclusive(suspended.Calls, 10, 110, "called back %u times in a second", suspended.Calls);
    zassert_equal(suspended.Taken, 0);

    suspended.IsSuspended = false;
    k_msleep(50);
    zassert_equal(suspended.Taken, 100, "never asked again");

    auto calls = suspended.Calls;
    k_msleep(1000);
    zassert_equal(suspended.Calls, calls, "still asking with nothing to send");
}

ZTEST(usb_cdc_acm, test_a_write_waits_for_a_driver_that_takes_nothing)
{
    UsbCdcAcm port(DEVICE_GET(suspended));
    uint32_t written = 0;

    zassert_equal(port.Write(data, TimeSpan::FromMilliseconds(100), written), ReturnCode::Timeout);
    zassert_equal(written, QueueLength);

    suspended.IsSuspended = false;
    zassert_equal(port.Write(data.Skip(written), TimeSpan::FromMilliseconds(100)), ReturnCode::Success);
    k_msleep(50);
    zassert_equal(suspended.Taken, data.GetLength());
}

ZTEST(usb_cdc_acm, test_one_destroyed_while_the_driver_takes_nothing_stops_asking)
{
    {
        UsbCdcAcm port(DEVICE_GET(suspended));
        zassert_equal(port.Write(data.Take(100)), ReturnCode::Success);
        k_msleep(100);
    }

    auto calls = suspended.Calls;
    k_msleep(1000);
    zassert_equal(suspended.Calls, calls, "still asking");
}
