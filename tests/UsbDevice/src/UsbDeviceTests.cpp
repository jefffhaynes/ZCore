#include <type_traits>
#include <zephyr/sys/byteorder.h>
#include <zephyr/ztest.h>
#include <zephyr/usb/class/usb_cdc.h>
#include "Array.h"
#include "ErrorConverter.h"
#include "UsbCdcAcm.h"
#include "UsbComputer.h"
#include "UsbDevice.h"

using namespace ZCore;

static_assert(!std::is_copy_constructible_v<UsbDevice> && !std::is_move_constructible_v<UsbDevice>);
static_assert(!std::is_copy_assignable_v<UsbDevice> && !std::is_move_assignable_v<UsbDevice>);

namespace
{
    constexpr uint16_t VendorId = 0x1234;
    constexpr uint16_t ProductId = 0xABCD;
    constexpr uint32_t BigLength = 3000;

    const auto* const Controller = DEVICE_DT_GET(DT_NODELABEL(zephyr_udc0));

    UsbDevice usb(Controller,
        {
            .VendorId = VendorId,
            .ProductId = ProductId,
            .Manufacturer = "ZCore",
            .Product = "Two ports",
            .MaxCurrent = Current::FromMilliamperes(250),
            .IsSelfPowered = true,
        });

    UsbCdcAcm<> commands(DEVICE_DT_GET(DT_NODELABEL(commands)));
    UsbCdcAcm<64, BigLength> samples(DEVICE_DT_GET(DT_NODELABEL(samples)));

    // As the computer finds a serial port in the descriptors.
    struct Port
    {
        uint8_t Interface = 0;
        uint8_t Name = 0;
        uint8_t Input = 0;
    };

    Port commandPort;
    Port samplePort;

    // Lets the device, and then the system work queue, hear of what the computer did.
    void Settle()
    {
        k_msleep(100);
    }

    Port FindPort(uint32_t index)
    {
        size_t length = 0;
        auto* start = UsbComputerGetConfiguration(&length);
        Span<const uint8_t> descriptors(start, length);
        Port port;
        uint32_t found = 0;

        while(!descriptors.IsEmpty())
        {
            uint8_t descriptorLength = 0;
            uint8_t type = 0;
            zassert_true(descriptors.TryGet(0, descriptorLength) && descriptors.TryGet(1, type) && descriptorLength > 0);

            uint8_t first = 0;
            (void) descriptors.TryGet(2, first);

            if(type == USB_DESC_INTERFACE)
            {
                uint8_t interfaceClass = 0;
                zassert_true(descriptors.TryGet(5, interfaceClass));

                if(interfaceClass == USB_BCC_CDC_CONTROL)
                {
                    port = { .Interface = first };
                    zassert_true(descriptors.TryGet(8, port.Name));
                }
            }

            uint8_t attributes = 0;
            (void) descriptors.TryGet(3, attributes);

            if(type == USB_DESC_ENDPOINT && attributes == USB_EP_TYPE_BULK && USB_EP_DIR_IS_IN(first))
            {
                port.Input = first;

                if(found++ == index)
                {
                    return port;
                }
            }

            descriptors = descriptors.Skip(descriptorLength);
        }

        zassert_unreachable("no port %u", index);
        return port;
    }

    void WaitForDevice()
    {
        for(uint32_t i = 0; i < 100 && !UsbComputerHasDevice(); i++)
        {
            k_msleep(10);
        }

        zassert_true(UsbComputerHasDevice());

        commandPort = FindPort(0);
        samplePort = FindPort(1);
        Settle();
    }

    bool HasText(uint8_t number, String expected)
    {
        Array<uint8_t, 255> text;
        size_t length = text.GetLength();
        zassert_ok(UsbComputerReadText(number, text.GetData(), &length));

        if(length != 2 + expected.GetLength() * 2)
        {
            return false;
        }

        uint32_t index = 2;

        for(auto character : expected)
        {
            if(!text.TryCompare(index, character) || !text.TryCompare(index + 1, 0))
            {
                return false;
            }

            index += 2;
        }

        return true;
    }

    void SetOpen(const Port& port, bool isOpen)
    {
        auto lines = isOpen ? SET_CONTROL_LINE_STATE_DTR | SET_CONTROL_LINE_STATE_RTS : 0;
        zassert_ok(UsbComputerSetLines(port.Interface, lines));
        Settle();
    }

    void* SetUp()
    {
        zassert_ok(UsbComputerStart());
        zassert_equal(usb.Start(), ReturnCode::Success);
        WaitForDevice();

        return nullptr;
    }

    void ClosePorts(void*)
    {
        SetOpen(commandPort, false);
        SetOpen(samplePort, false);
    }
}

ZTEST_SUITE(usb_device, nullptr, SetUp, ClosePorts, nullptr, nullptr);

ZTEST(usb_device, test_a_computer_finds_what_the_options_say)
{
    auto* device = UsbComputerGetDevice();

    zassert_equal(sys_le16_to_cpu(device->idVendor), VendorId);
    zassert_equal(sys_le16_to_cpu(device->idProduct), ProductId);
    zassert_true(HasText(device->iManufacturer, "ZCore"));
    zassert_true(HasText(device->iProduct, "Two ports"));
    zassert_not_equal(device->iSerialNumber, 0);
    zassert_true(UsbComputerIsHighSpeed());

    size_t length = 0;
    auto* configuration = reinterpret_cast<const struct usb_cfg_descriptor*>(UsbComputerGetConfiguration(&length));
    zassert_equal(configuration->bMaxPower, 125);
    zassert_equal(configuration->bmAttributes, USB_SCD_RESERVED | USB_SCD_SELF_POWERED);
}

ZTEST(usb_device, test_a_computer_finds_every_port_by_name)
{
    zassert_true(HasText(commandPort.Name, "Commands"));
    zassert_true(HasText(samplePort.Name, "Samples"));
}

ZTEST(usb_device, test_started_again_it_carries_on)
{
    SetOpen(commandPort, true);

    zassert_equal(usb.Start(), ReturnCode::Success);
    Settle();
    zassert_true(commands.IsOpen());
}

ZTEST(usb_device, test_a_start_that_failed_is_not_tried_again)
{
    // The first has the ports.
    static UsbDevice second(Controller, {});
    zassert_not_equal(second.Start(), ReturnCode::Success);
    zassert_equal(second.Start(), ReturnCode::InvalidState);

    zassert_true(HasText(commandPort.Name, "Commands"), "the first stopped");
}

ZTEST(usb_device, test_options_that_dont_fit_are_refused)
{
    static constexpr Array<char, 127> text = []
    {
        Array<char, 127> letters;
        letters.Fill('A');
        return letters;
    }();

    UsbDevice longName(Controller, { .Product = text.AsSpan() });
    zassert_equal(longName.Start(), ReturnCode::InvalidLength);

    UsbDevice hungry(Controller, { .MaxCurrent = Current::FromMilliamperes(501) });
    zassert_equal(hungry.Start(), ReturnCode::OutOfRange);
}

ZTEST(usb_device, test_a_port_is_open_while_a_program_has_it)
{
    zassert_false(commands.IsOpen());

    SetOpen(commandPort, true);
    zassert_true(commands.IsOpen());
    zassert_false(samples.IsOpen(), "that's the other one");

    SetOpen(samplePort, true);
    SetOpen(commandPort, false);
    zassert_false(commands.IsOpen());
    zassert_true(samples.IsOpen());
}

ZTEST(usb_device, test_a_pulled_cable_closes_the_port)
{
    SetOpen(commandPort, true);

    zassert_ok(UsbComputerUnplug());
    Settle();
    zassert_false(commands.IsOpen());

    zassert_ok(UsbComputerPlugIn());
    WaitForDevice();
    zassert_false(commands.IsOpen(), "nobody has opened it since");

    SetOpen(commandPort, true);
    zassert_true(commands.IsOpen());
}

ZTEST(usb_device, test_a_port_is_open_again_when_the_computer_wakes)
{
    SetOpen(commandPort, true);

    zassert_ok(UsbComputerSleep());
    Settle();
    zassert_false(commands.IsOpen());

    zassert_ok(UsbComputerWake());
    Settle();
    zassert_true(commands.IsOpen());
    zassert_false(samples.IsOpen());
}

ZTEST(usb_device, test_a_device_that_notices_the_cable_follows_it)
{
    UsbComputerLetDeviceDetectPower(true);
    SetOpen(commandPort, true);

    zassert_ok(UsbComputerCutPower());
    Settle();
    zassert_false(UsbComputerHasDevice());
    zassert_false(commands.IsOpen());

    zassert_ok(UsbComputerRestorePower());
    WaitForDevice();
    zassert_false(commands.IsOpen(), "nobody has opened it since");

    SetOpen(commandPort, true);
    zassert_true(commands.IsOpen());

    UsbComputerLetDeviceDetectPower(false);
}

ZTEST(usb_device, test_a_port_takes_as_much_as_its_buffer_holds)
{
    static Array<uint8_t, BigLength> sent;
    static Array<uint8_t, BigLength> received;
    uint32_t next = 0;

    for(auto& byte : sent)
    {
        byte = static_cast<uint8_t>(next++ * 7);
    }

    SetOpen(samplePort, true);
    zassert_equal(samples.Write(sent), ReturnCode::Success);

    Span<uint8_t> room = received;

    while(!room.IsEmpty())
    {
        size_t length = room.Take(512).GetLength();
        zassert_ok(UsbComputerRead(samplePort.Input, room.GetData(), &length, K_SECONDS(1)));
        room = room.Skip(length);
    }

    zassert_true(received.AsSpan().SequenceEquals(sent));
}
