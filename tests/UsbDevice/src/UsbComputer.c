#include "UsbComputer.h"

#include <zephyr/drivers/usb/udc.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/usb/class/usb_cdc.h>
#include <zephyr/usb/usbh.h>

#include <usbh_ch9.h>
#include <usbh_device.h>

// Zephyr has this, but in no header.
int usbh_device_set_configuration(struct usb_device* const device, const uint8_t number);

USBH_CONTROLLER_DEFINE(computer, DEVICE_DT_GET(DT_NODELABEL(zephyr_uhc0)));

static struct usb_device* GetDevice(void)
{
    return usbh_device_get_any(&computer);
}

int UsbComputerStart(void)
{
    int err = usbh_init(&computer);
    return err != 0 ? err : usbh_enable(&computer);
}

bool UsbComputerHasDevice(void)
{
    const struct usb_device* device = GetDevice();
    return device != NULL && device->state == USB_STATE_CONFIGURED;
}

bool UsbComputerIsHighSpeed(void)
{
    return GetDevice()->speed == USB_SPEED_SPEED_HS;
}

const struct usb_device_descriptor* UsbComputerGetDevice(void)
{
    return &GetDevice()->dev_desc;
}

const uint8_t* UsbComputerGetConfiguration(size_t* length)
{
    const struct usb_cfg_descriptor* configuration = GetDevice()->cfg_desc;
    *length = sys_le16_to_cpu(configuration->wTotalLength);
    return GetDevice()->cfg_desc;
}

int UsbComputerReadText(uint8_t number, uint8_t* text, size_t* length)
{
    const uint16_t english = 0x0409;
    struct usb_device* device = GetDevice();
    struct net_buf* buffer = usbh_xfer_buf_alloc(device, *length);

    if(buffer == NULL)
    {
        return -ENOMEM;
    }

    int err = usbh_req_desc(device, USB_DESC_STRING, number, english, *length, buffer);
    *length = buffer->len;
    memcpy(text, buffer->data, buffer->len);
    usbh_xfer_buf_free(device, buffer);

    return err;
}

int UsbComputerSetLines(uint8_t interface, uint16_t lines)
{
    const uint8_t toInterface = USB_REQTYPE_TYPE_CLASS << 5 | USB_REQTYPE_RECIPIENT_INTERFACE;
    return usbh_req_setup(GetDevice(), toInterface, SET_CONTROL_LINE_STATE, lines, interface, 0, NULL);
}

static int OnTransferEnd(struct usb_device* device, struct uhc_transfer* transfer)
{
    k_sem_give(transfer->priv);
    return 0;
}

int UsbComputerRead(uint8_t endpoint, uint8_t* data, size_t* length, k_timeout_t timeout)
{
    struct usb_device* device = GetDevice();
    struct k_sem ended;
    k_sem_init(&ended, 0, 1);

    struct net_buf* buffer = usbh_xfer_buf_alloc(device, *length);
    struct uhc_transfer* transfer = usbh_xfer_alloc(device, endpoint, OnTransferEnd, &ended);
    *length = 0;

    if(buffer == NULL || transfer == NULL)
    {
        return -ENOMEM;
    }

    int err = usbh_xfer_buf_add(device, transfer, buffer);
    err = err != 0 ? err : usbh_xfer_enqueue(device, transfer);

    if(err == 0)
    {
        err = k_sem_take(&ended, timeout);

        if(err != 0)
        {
            usbh_xfer_dequeue(device, transfer);
            k_sem_take(&ended, K_FOREVER);
        }
        else
        {
            err = transfer->err;
        }
    }

    *length = buffer->len;
    memcpy(data, buffer->data, buffer->len);

    uhc_xfer_free(computer.dev, transfer);
    usbh_xfer_buf_free(device, buffer);

    return err;
}

int UsbComputerSleep(void)
{
    return uhc_bus_suspend(computer.dev);
}

int UsbComputerWake(void)
{
    return uhc_bus_resume(computer.dev);
}

int UsbComputerUnplug(void)
{
    return uhc_bus_suspend(computer.dev);
}

int UsbComputerPlugIn(void)
{
    // To a computer it's another device, even if it was there before.
    usbh_device_free(computer.root);
    computer.root = usbh_device_alloc(&computer);

    if(computer.root == NULL)
    {
        return -ENOMEM;
    }

    computer.root->state = USB_STATE_DEFAULT;
    computer.root->speed = USB_SPEED_SPEED_HS;

    int err = usbh_device_init(computer.root);

    // Zephyr 4.5 leaves this to the caller, and before that it does nothing the second time.
    return err != 0 ? err : usbh_device_set_configuration(computer.root, 1);
}

void UsbComputerLetDeviceDetectPower(bool canDetect)
{
    struct udc_data* controller = DEVICE_DT_GET(DT_NODELABEL(zephyr_udc0))->data;
    controller->caps.can_detect_vbus = canDetect;
}

int UsbComputerCutPower(void)
{
    return uhc_disable(computer.dev);
}

int UsbComputerRestorePower(void)
{
    return uhc_enable(computer.dev);
}
