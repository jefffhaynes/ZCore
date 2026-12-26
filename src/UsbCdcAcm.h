#pragma once

#include "Array.h"
#include "Atomic.h"
#include "Timer.h"
#include "Uart.h"

#include <zephyr/usb/usbd.h>

#if !defined(CONFIG_USB_DEVICE_STACK_NEXT) || !defined(CONFIG_USBD_CDC_ACM_CLASS)
#error "UsbCdcAcm.h needs the USB device_next stack with CDC ACM (CONFIG_USB_DEVICE_STACK_NEXT, CONFIG_USBD_CDC_ACM_CLASS)"
#endif

namespace ZCore
{

// A UsbCdcAcm with buffers of any size.
class UsbCdcAcmBase : public UartBase
{
    public:
        ReturnCode SetBaudRate(uint32_t baudRate) override
        {
            return ReturnCode::NotSupported;
        }

#if defined(CONFIG_UART_LINE_CTRL)
        // Whether a program on the computer has the port open. While the computer sleeps, none does.
        //
        // Without a UsbDevice, the app has to give its USB device OnMessage, or a port that was open when the cable was
        // pulled stays open.
        bool IsOpen() const
        {
            return !_isSuspended.Load() && IsTerminalReady(GetDevice()) && !IsLeftOpen(GetDevice());
        }

        // For usbd_msg_register_cb, or an app's own function there to call.
        static void OnMessage(struct usbd_context*, const struct usbd_msg* message)
        {
            switch(message->type)
            {
                case USBD_MSG_CDC_ACM_CONTROL_LINE_STATE:
                    _leftOpen.Store(_leftOpen.Load() & ~GetBit(message->dev));
                    break;

                // All that a device with power of its own may notice of a pulled cable, but no more than that.
                case USBD_MSG_SUSPEND:
                    _isSuspended.Store(true);
                    break;

                case USBD_MSG_RESUME:
                    _isSuspended.Store(false);
                    break;

                case USBD_MSG_RESET:
                case USBD_MSG_CONFIGURATION:
                case USBD_MSG_VBUS_REMOVED:
                    _leftOpen.Store(FindTerminalsReady());
                    _isSuspended.Store(false);
                    break;

                default:
                    break;
            }
        }
#endif

    protected:
        UsbCdcAcmBase(const struct device* device, Span<uint8_t> readBuffer, Span<uint8_t> writeBuffer,
            TimeSpan writeTimeout)
            : UartBase(device, readBuffer, writeBuffer, writeTimeout)
        {
            // Nobody else subscribes to it, so there's room.
            (void) _retryTimer.Expired.Subscribe<&UsbCdcAcmBase::OnRetry>(this);
        }

        ~UsbCdcAcmBase()
        {
            Detach();
        }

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

#if defined(CONFIG_UART_LINE_CTRL)
#define ZCORE_USB_PORT(node) DEVICE_DT_GET(node),
        static constexpr Array<const struct device*, DT_NUM_INST_STATUS_OKAY(zephyr_cdc_acm_uart)> Ports{
            DT_FOREACH_STATUS_OKAY(zephyr_cdc_acm_uart, ZCORE_USB_PORT)
        };
#undef ZCORE_USB_PORT

        static_assert(Ports.GetLength() <= 32, "_leftOpen has a bit for each port");

        static inline Atomic<bool> _isSuspended = false;

        // The ports whose program went with the last connection. Zephyr goes on saying that the terminal is ready.
        static inline Atomic<uint32_t> _leftOpen = 0;

        static bool IsLeftOpen(const struct device* port)
        {
            return (_leftOpen.Load() & GetBit(port)) != 0;
        }

        // DTR, which a computer sets when a program opens the port, and clears when it closes it.
        static bool IsTerminalReady(const struct device* port)
        {
            uint32_t isReady = 0;
            return uart_line_ctrl_get(port, UART_LINE_CTRL_DTR, &isReady) == 0 && isReady != 0;
        }

        static uint32_t FindTerminalsReady()
        {
            uint32_t ready = 0;

            for(auto* port : Ports)
            {
                ready |= IsTerminalReady(port) ? GetBit(port) : 0;
            }

            return ready;
        }

        static uint32_t GetBit(const struct device* device)
        {
            uint32_t bit = 1;

            for(auto* port : Ports)
            {
                if(port == device)
                {
                    return bit;
                }

                bit <<= 1;
            }

            return 0;
        }
#endif
};

// Something has to start USB: a UsbDevice, CONFIG_CDC_ACM_SERIAL_INITIALIZE_AT_BOOT or the app.
//
// A Write can't wait in a DataReceived handler, or elsewhere on the system work queue, unless
// CONFIG_USBD_CDC_ACM_WORKQUEUE is on. It returns InvalidState there.
template<uint32_t ReadBufferSize = 512, uint32_t WriteBufferSize = ReadBufferSize>
class UsbCdcAcm : private UartBuffers<ReadBufferSize, WriteBufferSize>, public UsbCdcAcmBase
{
    public:
        UsbCdcAcm(const struct device* device, TimeSpan writeTimeout = TimeSpan::Zero())
            : UsbCdcAcmBase(device, this->_readBuffer, this->_writeBuffer, writeTimeout)
        {
        }
};

}
