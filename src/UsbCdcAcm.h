#pragma once

#include "Timer.h"
#include "Uart.h"

#if !defined(CONFIG_USB_DEVICE_STACK_NEXT) || !defined(CONFIG_USBD_CDC_ACM_CLASS)
#error "UsbCdcAcm.h needs the USB device_next stack with CDC ACM (CONFIG_USB_DEVICE_STACK_NEXT, CONFIG_USBD_CDC_ACM_CLASS)"
#endif

// The USB device is brought up by CONFIG_CDC_ACM_SERIAL_INITIALIZE_AT_BOOT or the app.
//
// A Write can't wait in a DataReceived handler, or elsewhere on the system work queue, unless
// CONFIG_USBD_CDC_ACM_WORKQUEUE is on. It returns InvalidState there.
class UsbCdcAcm : public Uart
{
    public:
        UsbCdcAcm(const struct device* device, TimeSpan writeTimeout = TimeSpan::Zero())
            : Uart(device, writeTimeout)
        {
            // Nobody else subscribes to it, so there's room.
            (void) _retryTimer.Expired.Subscribe<&UsbCdcAcm::OnRetry>(this);
        }

        ~UsbCdcAcm()
        {
            Detach();
        }

        ReturnCode SetBaudRate(uint32_t baudRate) override
        {
            return ReturnCode::NotSupported;
        }

    protected:
        ReturnCode OnInitialize() override
        {
            return FailIfNotReady();
        }

        bool IsTransmitThread() const override
        {
#if defined(CONFIG_USBD_CDC_ACM_WORKQUEUE)
            return false;
#else
            return k_current_get() == k_work_queue_thread_get(&k_sys_work_q);
#endif
        }

        // Zephyr 4.5's driver can say it has room when it's full, as while the bus is suspended. Left on, it would call
        // back without a break, and hold up every thread below its work queue.
        void OnNothingTaken() override
        {
            uart_irq_tx_disable(GetDevice());

            auto rc = _retryTimer.Start(RetryInterval);
            Debug::WriteIfError(rc);
        }

    private:
        static constexpr TimeSpan RetryInterval = TimeSpan::FromMilliseconds(10);

        Timer _retryTimer{HandlerContext::Interrupt};

        ReturnCode OnRetry()
        {
            uart_irq_tx_enable(GetDevice());
            return ReturnCode::Success;
        }
};
