#pragma once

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
};
