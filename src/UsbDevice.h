#pragma once

#include <zephyr/sys/byteorder.h>
#include <zephyr/usb/usbd.h>
#include "Array.h"
#include "CoreString.h"
#include "Current.h"
#include "Debug.h"
#include "Device.h"
#include "ErrorConverter.h"
#include "ReturnCode.h"

#if !defined(CONFIG_USB_DEVICE_STACK_NEXT)
#error "UsbDevice.h needs the USB device_next stack (CONFIG_USB_DEVICE_STACK_NEXT)"
#endif

#if defined(CONFIG_USBD_CDC_ACM_CLASS)
#include "UsbCdcAcm.h"
#endif

namespace ZCore
{

struct UsbDeviceOptions
{
    // A product for sale needs numbers of its own. Zephyr's, 0x2FE3 and 0x0004, are for its examples.
    uint16_t VendorId = 0;
    uint16_t ProductId = 0;

    // In ASCII, up to 126 characters. The text isn't copied, so it must outlive the device.
    String Manufacturer;
    String Product;

    // The most that it takes from the computer, up to 500 mA.
    Current MaxCurrent = Current::FromMilliamperes(100);

    // Whether it has power of its own as well.
    bool IsSelfPowered = false;
};

// A computer sees everything that the app has for USB, such as each zephyr,cdc-acm-uart in the devicetree, whose label is
// the name of its port. So an app can have only one of these.
//
// With CONFIG_HWINFO its serial number is the chip's ID, so that a computer knows it again on another socket.
class UsbDevice : public Device
{
public:
    // `controller` is the devicetree's zephyr_udc0 on most boards.
    UsbDevice(const struct device* controller, const UsbDeviceOptions& options)
        : Device(controller), _options(options),
          _manufacturer(CreateText(USBD_DUT_STRING_MANUFACTURER, options.Manufacturer)),
          _product(CreateText(USBD_DUT_STRING_PRODUCT, options.Product))
    {
        k_mutex_init(&_context.mutex);
        _context.name = "UsbDevice";
        _context.dev = controller;
        _context.fs_desc = &_fullSpeed.Device;
        _context.hs_desc = &_highSpeed.Device;
    }

    UsbDevice(const UsbDevice&) = delete;
    UsbDevice& operator=(const UsbDevice&) = delete;
    UsbDevice(UsbDevice&&) = delete;
    UsbDevice& operator=(UsbDevice&&) = delete;

    ReturnCode Start()
    {
        if(_options.Manufacturer.GetLength() > MaxTextLength || _options.Product.GetLength() > MaxTextLength)
        {
            return ReturnCode::InvalidLength;
        }

        if(_options.MaxCurrent < Current::Zero() || _options.MaxCurrent > MostCurrent)
        {
            return ReturnCode::OutOfRange;
        }

        if(_isStarted)
        {
            return ReturnCode::Success;
        }

        // Zephyr still has what a start that failed gave it, so there's no trying again.
        if(_hasTried)
        {
            return ReturnCode::InvalidState;
        }

        _hasTried = true;

        Describe(_fullSpeed);
        Describe(_highSpeed);

        auto rc = AddTexts();
        CHECK_RETURN_CODE(rc);

        if(USBD_SUPPORTS_HIGH_SPEED && usbd_caps_speed(&_context) == USBD_SPEED_HS)
        {
            rc = AddConfiguration(USBD_SPEED_HS, _highSpeed);
            CHECK_RETURN_CODE(rc);
        }

        rc = AddConfiguration(USBD_SPEED_FS, _fullSpeed);
        CHECK_RETURN_CODE(rc);

        usbd_self_powered(&_context, _options.IsSelfPowered);

        rc = ErrorConverter::Convert(usbd_msg_register_cb(&_context, OnMessage));
        CHECK_RETURN_CODE(rc);

        rc = ErrorConverter::Convert(usbd_init(&_context));
        CHECK_RETURN_CODE(rc);

        // A controller that notices the cable says so even if it was there first, and OnMessage does the rest.
        if(!usbd_can_detect_vbus(&_context))
        {
            rc = ErrorConverter::Convert(usbd_enable(&_context));
            CHECK_RETURN_CODE(rc);
        }

        _isStarted = true;

        return ReturnCode::Success;
    }

private:
    // What a computer that connects at one speed is told.
    struct Descriptors
    {
        struct usb_device_descriptor Device = {};
        struct usb_cfg_descriptor Configuration = {};
        struct usbd_config_node Node = {};
    };

    // A descriptor's length is a byte, and each character takes two.
    static constexpr uint32_t MaxTextLength = (UINT8_MAX - sizeof(struct usb_desc_header)) / sizeof(uint16_t);

    static constexpr Current MostCurrent = Current::FromMilliamperes(500);
    static constexpr Current CurrentUnit = Current::FromMilliamperes(2);

    static constexpr uint8_t ConfigurationNumber = 1;

    static constexpr uint16_t English = sys_cpu_to_le16(0x0409);

    UsbDeviceOptions _options;
    bool _hasTried = false;
    bool _isStarted = false;
    struct usbd_context _context = {};
    Descriptors _fullSpeed;
    Descriptors _highSpeed;

    struct usbd_desc_node _language = {
        .str = { .utype = USBD_DUT_STRING_LANG },
        .ptr = &English,
        .bLength = sizeof(struct usb_string_descriptor),
        .bDescriptorType = USB_DESC_STRING,
    };

    struct usbd_desc_node _manufacturer;
    struct usbd_desc_node _product;

#if defined(CONFIG_HWINFO)
    struct usbd_desc_node _serialNumber = {
        .str = { .utype = USBD_DUT_STRING_SERIAL_NUMBER, .ascii7 = true, .use_hwinfo = true },
        .bDescriptorType = USB_DESC_STRING,
    };
#endif

    static struct usbd_desc_node CreateText(enum usbd_str_desc_utype type, String text)
    {
        return {
            .str = { .utype = type, .ascii7 = true },
            .ptr = text.GetData(),
            .bLength = static_cast<uint8_t>(sizeof(struct usb_desc_header) + text.GetLength() * sizeof(uint16_t)),
            .bDescriptorType = USB_DESC_STRING,
        };
    }

    void Describe(Descriptors& descriptors) const
    {
        auto& device = descriptors.Device;
        device.bLength = sizeof(device);
        device.bDescriptorType = USB_DESC_DEVICE;
        device.bcdUSB = sys_cpu_to_le16(USB_SRN_2_0);
        device.bMaxPacketSize0 = USB_CONTROL_EP_MPS;
        device.idVendor = sys_cpu_to_le16(_options.VendorId);
        device.idProduct = sys_cpu_to_le16(_options.ProductId);
        device.bcdDevice = sys_cpu_to_le16(USB_BCD_DRN);

        // This says that other descriptors tell which interfaces make up one function, as a serial port has two.
        device.bDeviceClass = USB_BCC_MISCELLANEOUS;
        device.bDeviceSubClass = 2;
        device.bDeviceProtocol = 1;

        auto& configuration = descriptors.Configuration;
        configuration.bLength = sizeof(configuration);
        configuration.bDescriptorType = USB_DESC_CONFIGURATION;
        configuration.bConfigurationValue = ConfigurationNumber;
        configuration.bmAttributes = USB_SCD_RESERVED | (_options.IsSelfPowered ? USB_SCD_SELF_POWERED : 0);
        configuration.bMaxPower = static_cast<uint8_t>(_options.MaxCurrent / CurrentUnit + 0.5f);

        descriptors.Node.desc = &configuration;
    }

    ReturnCode AddTexts()
    {
        // The language has to be first.
        for(auto* text : { &_language, &_manufacturer, &_product })
        {
            auto rc = ErrorConverter::Convert(usbd_add_descriptor(&_context, text));
            CHECK_RETURN_CODE(rc);
        }

#if defined(CONFIG_HWINFO)
        return ErrorConverter::Convert(usbd_add_descriptor(&_context, &_serialNumber));
#else
        return ReturnCode::Success;
#endif
    }

    ReturnCode AddConfiguration(enum usbd_speed speed, Descriptors& descriptors)
    {
        auto rc = ErrorConverter::Convert(usbd_add_configuration(&_context, speed, &descriptors.Node));
        CHECK_RETURN_CODE(rc);

        // For a device that has already gone into its mode for new firmware.
        static constexpr const char* const leftOut[] = { "dfu_dfu", nullptr };

        return ErrorConverter::Convert(usbd_register_all_classes(&_context, speed, ConfigurationNumber, leftOut));
    }

    static void OnMessage(struct usbd_context* context, const struct usbd_msg* message)
    {
#if defined(CONFIG_USBD_CDC_ACM_CLASS) && defined(CONFIG_UART_LINE_CTRL)
        UsbCdcAcmBase::OnMessage(context, message);
#endif

        if(!usbd_can_detect_vbus(context))
        {
            return;
        }

        if(message->type == USBD_MSG_VBUS_READY)
        {
            Debug::WriteIfError(ErrorConverter::Convert(usbd_enable(context)));
        }
        else if(message->type == USBD_MSG_VBUS_REMOVED)
        {
            Debug::WriteIfError(ErrorConverter::Convert(usbd_disable(context)));
        }
    }
};

}
