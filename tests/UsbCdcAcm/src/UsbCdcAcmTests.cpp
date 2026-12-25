#include <zephyr/device.h>
#include <zephyr/kernel.h>
#include <zephyr/ztest.h>
#include "Array.h"
#include "ErrorConverter.h"
#include "TimeSpan.h"
#include "UsbCdcAcm.h"
#include "Work.h"

// Zephyr's own driver, sending from the system work queue, which is what it does by default. There's no host,
// but it still takes at least a packet's worth, which is 64 bytes.
#if defined(CONFIG_USBD_CDC_ACM_WORKQUEUE)
#error "This needs the driver to share the system work queue"
#endif

namespace
{
    // As big as Uart's own transmit queue.
    constexpr uint32_t QueueLength = 512;

    // More than the queue holds.
    const Array<uint8_t, QueueLength + 50> data = {};

    UsbCdcAcm serial(DEVICE_DT_GET(DT_NODELABEL(serial)), TimeSpan::FromSeconds(1));

    // Writes made on the system work queue, as those in a DataReceived handler are.
    struct Handler
    {
        ReturnCode Result = ReturnCode::NotImplemented;
        uint32_t Written = 0;

        // That of a write that waits because the port has a write timeout.
        ReturnCode NextResult = ReturnCode::NotImplemented;

        ReturnCode OnWork()
        {
            Result = serial.Write(data, TimeSpan::PositiveInfinity(), Written);
            NextResult = serial.Write(data);
            return ReturnCode::Success;
        }
    };
}

ZTEST_SUITE(usb_cdc_acm, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(usb_cdc_acm, test_a_write_does_not_wait_on_the_work_queue_the_driver_sends_from)
{
    static Handler handler;
    static Work work;

    zassert_equal(work.Worker.Subscribe<&Handler::OnWork>(&handler), ReturnCode::Success);
    zassert_equal(work.Run(), ReturnCode::Success);

    // The test's thread is ahead of the work queue's, and this lets that one run.
    k_msleep(100);

    zassert_equal(handler.Result, ReturnCode::InvalidState);
    zassert_equal(handler.Written, QueueLength);
    zassert_equal(handler.NextResult, ReturnCode::InvalidState);

    // The driver could send once the handler was done, so there's room for the rest.
    zassert_equal(serial.Write(data.Skip(handler.Written), TimeSpan::FromSeconds(1)), ReturnCode::Success);
}
