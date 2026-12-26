#include <zephyr/device.h>
#include <zephyr/drivers/display.h>
#include <zephyr/ztest.h>
#include "Array.h"
#include "Display.h"

using namespace ZCore;

namespace
{
    constexpr uint32_t Width = 16;
    constexpr uint32_t Height = 8;

    using Pixel = uint16_t;

    struct Panel
    {
        uint32_t Writes;
        uint16_t X;
        uint16_t Y;
        display_buffer_descriptor Descriptor;
    };

    Panel panel;

    int Write(const struct device*, const uint16_t x, const uint16_t y,
        const struct display_buffer_descriptor* descriptor, const void*)
    {
        // As Zephyr's ILI9xxx, ST7789V, GC9x01x and Renesas RA drivers have it, among others.
        if(descriptor->pitch * descriptor->height * sizeof(Pixel) > descriptor->buf_size)
        {
            return -EINVAL;
        }

        panel.Writes++;
        panel.X = x;
        panel.Y = y;
        panel.Descriptor = *descriptor;

        return 0;
    }

    void GetCapabilities(const struct device*, struct display_capabilities* capabilities)
    {
        *capabilities = {};
        capabilities->x_resolution = Width;
        capabilities->y_resolution = Height;
        capabilities->supported_pixel_formats = PIXEL_FORMAT_RGB_565;
        capabilities->current_pixel_format = PIXEL_FORMAT_RGB_565;
    }

    DEVICE_API(display, api) =
    {
        .write = Write,
        .get_capabilities = GetCapabilities,
    };

    DEVICE_DEFINE(panel, "panel", nullptr, nullptr, nullptr, nullptr, POST_KERNEL, CONFIG_DISPLAY_INIT_PRIORITY,
        &api);

    // An image in a buffer that's wider than it.
    constexpr uint32_t Stride = 10;
    constexpr uint32_t ImageWidth = 6;
    constexpr uint32_t ImageHeight = 4;

    const Array<Pixel, Stride * ImageHeight> pixels = {};

    Span2D<const Pixel> GetImage()
    {
        return Span2D<const Pixel>(pixels.GetData(), ImageWidth, ImageHeight, Stride);
    }

    void Reset(void*)
    {
        panel = {};
    }
}

ZTEST_SUITE(display, nullptr, nullptr, Reset, nullptr, nullptr);

ZTEST(display, test_part_of_a_buffer_is_written)
{
    Display display(DEVICE_GET(panel), PIXEL_FORMAT_RGB_565);

    zassert_equal(display.Initialize(), ReturnCode::Success);
    zassert_equal(display.Write(2, 3, GetImage()), ReturnCode::Success);

    zassert_equal(panel.Writes, 1);
    zassert_equal(panel.X, 2);
    zassert_equal(panel.Y, 3);
    zassert_equal(panel.Descriptor.width, ImageWidth);
    zassert_equal(panel.Descriptor.height, ImageHeight);
    zassert_equal(panel.Descriptor.pitch, Stride);
    zassert_equal(panel.Descriptor.buf_size, sizeof(Pixel) * Stride * ImageHeight);
}

ZTEST(display, test_what_is_off_the_edge_is_left_out)
{
    Display display(DEVICE_GET(panel), PIXEL_FORMAT_RGB_565);

    zassert_equal(display.Initialize(), ReturnCode::Success);
    zassert_equal(display.Write(Width - 1, Height - 2, GetImage()), ReturnCode::Success);
    zassert_equal(panel.Descriptor.width, 1);
    zassert_equal(panel.Descriptor.height, 2);

    zassert_equal(display.Write(Width, 0, GetImage()), ReturnCode::Success);
    zassert_equal(panel.Writes, 1);
}
