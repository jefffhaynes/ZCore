# ZCore

[![CI](https://github.com/jefffhaynes/ZCore/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/jefffhaynes/ZCore/actions/workflows/ci.yml)

ZCore is a C++20 library for writing firmware on the [Zephyr RTOS](https://zephyrproject.org).
It wraps Zephyr's kernel, drivers, storage and networking in small classes, and adds the types
that firmware keeps needing, such as spans, strings, units, filters and streams.

- **Errors are hard to miss.** A call that can fail returns a `ReturnCode`, and the compiler warns
  if it's ignored. There are no exceptions.
- **Buffers know their length.** Functions take a `Span` rather than a pointer and a size.
- **Quantities have types.** A timeout is a `TimeSpan` and a supply is a `Voltage`, so
  milliseconds can't be passed for seconds.
- **It doesn't use the heap.** Every object holds the memory it needs.
- **It isn't tied to a chip.** Nearly all of it works on any SoC that Zephyr has drivers for.

Many of the names follow .NET's, so `TimeSpan`, `DateTime` and `BinaryPrimitives` work much as
they do there.

> [!WARNING]
> ZCore is extremely beta and should be used with caution. All APIs are subject to change.

**Contents:** [Getting started](#getting-started) · [The basics](#the-basics) ·
[What's in it](#whats-in-it) · [Versions](#versions) · [Working on it](#working-on-it)

## Getting started

ZCore is headers only, and a Zephyr module. Add it to an app as a git submodule:

```sh
git submodule add https://github.com/jefffhaynes/ZCore.git src/Core
```

Name its folder in the app's `CMakeLists.txt`, before `find_package(Zephyr)`:

```cmake
list(APPEND ZEPHYR_EXTRA_MODULES ${CMAKE_CURRENT_LIST_DIR}/src/Core)
```

Then turn it on in `prj.conf`, along with the Zephyr options for what the app uses:

```
CONFIG_ZCORE=y
CONFIG_GPIO=y
```

That also turns on C++20 and the full C++ library, and puts the headers on the app's include
path. This is then a whole `main.cpp`, for any board with an LED and a button. The LED blinks,
and the button changes how fast:

```cpp
#include "Button.h"
#include "Debug.h"
#include "Gpio.h"
#include "Timer.h"

using namespace ZCore;

class Blinker
{
public:
    ReturnCode Start()
    {
        CHECK_RETURN_CODE(_led.Configure(GpioDirection::OutInactive));

        CHECK_RETURN_CODE(_timer.Expired.Subscribe<&Blinker::OnTick>(this));
        CHECK_RETURN_CODE(_button.Pressed.Subscribe<&Blinker::OnPressed>(this));

        CHECK_RETURN_CODE(_button.Initialize());

        return _timer.Start(Slow, TimerMode::Repeating);
    }

private:
    static constexpr TimeSpan Slow = TimeSpan::FromMilliseconds(500);
    static constexpr TimeSpan Fast = TimeSpan::FromMilliseconds(100);

    Gpio _led{GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios)};
    Button _button{GPIO_DT_SPEC_GET(DT_ALIAS(sw0), gpios)};
    Timer _timer;
    bool _isLit = false;
    bool _isFast = false;

    ReturnCode OnTick()
    {
        _isLit = !_isLit;
        return _led.Set(_isLit);
    }

    ReturnCode OnPressed()
    {
        _isFast = !_isFast;
        return _timer.Start(_isFast ? Fast : Slow, TimerMode::Repeating);
    }
};

Blinker blinker;

int main()
{
    Debug::WriteIfError(blinker.Start());
    return 0;
}
```

Everything is in the namespace `ZCore`, apart from macros such as `CHECK_RETURN_CODE`. The examples
from here on leave `using namespace ZCore;` out. If an app has a type of its own with the same name as
one of ZCore's, such as `Timer`, the app's is `::Timer` and ZCore's is `ZCore::Timer`.

### Options

| Option | |
|---|---|
| `CONFIG_ZCORE_DEBUG_SILENT` | Leaves `Debug`'s output out of the image |
| `CONFIG_ZCORE_EVENT_SUBSCRIBERS` | The most subscribers one `EventHandler` can have, 4 by default |

A class also needs the Zephyr options for what it wraps, which are listed [below](#whats-in-it).

For another library to use the headers, add `target_link_libraries(<library> PRIVATE ZCore)`.

### Without the module

An app can do without the module: put `src`, `src/Units` and `src/Streams` on the include path,
set `CONFIG_CPP`, `CONFIG_STD_CPP20` and `CONFIG_REQUIRES_FULL_LIBCPP`, and define the options
above without the `CONFIG_`. The classes that are [Nordic only](#nordic-only) need `src/Nordic` too.

## The basics

### Errors

A function that can fail returns a `ReturnCode`, and gives its result through a reference.
`CHECK_RETURN_CODE` returns from the calling function if there was an error, so it does what an
exception would, in plain sight:

```cpp
ReturnCode MeasureSupply(Adc& adc, Voltage& supply)
{
    Voltage divided;
    CHECK_RETURN_CODE(adc.SampleVoltage(divided));

    supply = divided * 2;

    return ReturnCode::Success;
}
```

Zephyr's own error numbers become `ReturnCode`s through `ErrorConverter::Convert`. To drop an
error on purpose, cast it to `void`. `Debug::WriteIfError` prints one where it can't be returned,
such as in `main`.

### Events

An `EventHandler<...>` is an event that others subscribe to. Its handlers are methods that take
the event's arguments and return a `ReturnCode`:

```cpp
class Thermostat
{
public:
    EventHandler<Temperature> TemperatureChanged;

    ReturnCode Update(Temperature temperature)
    {
        return TemperatureChanged.Invoke(temperature);
    }
};

class Fan
{
public:
    ReturnCode Initialize(Thermostat& thermostat)
    {
        return thermostat.TemperatureChanged.Subscribe<&Fan::OnTemperatureChanged>(this);
    }

private:
    ReturnCode OnTemperatureChanged(Temperature temperature)
    {
        Debug::WriteLine("%.1f C", temperature.ToCelsius());
        return ReturnCode::Success;
    }
};
```

`Invoke` calls the handlers one after another, right there, and stops at the first that returns an
error. There's no unsubscribing.

### Where handlers run

A `Timer` or a `GpioInterrupt` calls its handlers on a work queue, where they can use a driver or
take a lock, unless it's told to call them in the interrupt itself, where they can't wait for
anything:

| Handlers run | `Timer` | `GpioInterrupt` |
|---|---|---|
| On the system work queue | `Timer timer;` | `GpioInterrupt pin{spec};` |
| In the interrupt | `Timer timer{HandlerContext::Interrupt};` | `GpioInterrupt pin{spec, HandlerContext::Interrupt};` |
| On a `WorkQueue` of the app's | `Timer timer{queue};` | `GpioInterrupt pin{spec, queue};` |

`QDec` takes a `HandlerContext` too. `QDec(device)`, without one, is deprecated: its handlers run in
the interrupt for now, but will run on the system work queue in a later version.

`Button` and `PollingSensor` use the system work queue.

### Starting and waiting

A second `Start` or `Initialize` returns `Success` and changes nothing. Where it has arguments, that's only
if they're the same again. Others give `InvalidState`, as does `Gpio::Configure` with another direction.
There are two exceptions:

- A `Timer` or an `Oscillator` that's running starts over with the new period.
- A `Thread` that's running gives `InvalidState`, because each start is a run of its own.

A wait with no timeout, such as `Mutex::Lock()` or `Event::Wait(flags)`, waits forever, except that a read from
a stream waits for a second. Pass `TimeSpan::Zero()` not to wait at all.

### Lifetime

The kernel or a driver keeps a pointer to an object that calls back, such as a `Timer` or a `Uart`,
once it's been started or initialized. An event keeps one to each of its subscribers. So keep these
for as long as the program runs, as globals or as members of one.

Some of them can be destroyed after all: `Timer`, `Work`, `GpioInterrupt`, `Button`, `Uart` and
`QDec`, though not by their own handlers, and a `Thread` once it's been joined. A `Lock`, a file or
a connection can come and go with the function that uses it.

### Memory

`Array<T, N>` holds elements, and a `Span<T>` points at someone else's. `Span` has `Take`, `Skip`
and `CopyTo`, which check their lengths, and works in a range-for. `SpanReader` and `SpanWriter` go
through one in order, in either byte order:

```cpp
struct Header
{
    uint8_t Version;
    uint16_t Length;
    uint32_t Sequence;
};

ReturnCode ReadHeader(Span<const uint8_t> packet, Header& header)
{
    SpanReader<const uint8_t> reader(packet, Endianness::BigEndian);
    return reader.Read(header.Version, header.Length, header.Sequence);
}
```

### Units

A unit is made from a number with `From...`, and gives one back with `To...`. `UnitOperators.h` has
the arithmetic between different units, and literals, which need a decimal point:

```cpp
#include "UnitOperators.h"

constexpr Power GetPower(Voltage supply, Resistance load)
{
    return supply * (supply / load);
}

static_assert(GetPower(5.0_V, 10.0_Ohm) == 2.5_W);
```

### Text

A `String` points at characters and knows how many there are, so it needn't end in a null.
`StringFormatter` writes one into a buffer, and `Debug` writes to SEGGER RTT if that's on, or else
through `printk`. Both take `printf`'s common formats:

```cpp
ReturnCode Report(OutputStream& stream, Temperature temperature)
{
    Debug::WriteLine("Temperature: %.1f C", temperature.ToCelsius(), DebugColor::Green);

    Array<char, 32> buffer;
    auto line = StringFormatter::Format(buffer, "T=%.1f\r\n", temperature.ToCelsius());

    return stream.Write(line);
}
```

### Settings

A `Setting` is a value that survives a restart. An app lists its own in one class:

```cpp
class AppSettings : public SettingsBase
{
public:
    static inline Setting<float> Brightness{"app/brightness", 0.5f, Range<float>(0, 1)};
    static inline Setting<TimeSpan> SleepAfter{"app/sleep", TimeSpan::FromMinutes(5)};

    static ReturnCode Load()
    {
        static SettingBase* settings[] = {&Brightness, &SleepAfter};
        return SettingsBase::Load(settings);
    }
};
```

After `AppSettings::Load()`, `Brightness.Get()` is the stored value, or the default if there's none.
A setting that isn't in the list is never loaded. `Set` saves a new value, held within the range. For
one that changes often, make the `Setting` with `SaveMode::Throttled` as its last argument, and it's
saved every few seconds instead of each time. A struct of up to 252 bytes can be a setting too, and is
saved whole or not at all.

This uses Zephyr's settings, so it needs `CONFIG_SETTINGS` and a place to keep them, such as
`CONFIG_SETTINGS_NVS`.

### Streams and files

A file, a UART, a TCP connection and a buffer are all an `InputStream`, an `OutputStream` or both.
So the same code can read from or write to any of them:

```cpp
ReturnCode SaveReading(uint32_t id, float value)
{
    StorageOutputStream file("/logging/reading", FileMode::Create);
    StreamWriter writer(file);

    CHECK_RETURN_CODE(writer.Write(id));
    CHECK_RETURN_CODE(writer.Write(value));

    return file.Close();
}
```

`FileSystem::Mount` mounts littlefs at `/logging`. A new partition gives `NotFound`, and needs
`FileSystem::Format` first. The files go in `storage_partition`, unless the devicetree chooses
another. An app that also has settings in flash has to choose one, because they're in
`storage_partition` too:

```dts
/ {
    chosen {
        zcore,file-partition = &files_partition;
    };
};
```

`LittleFileSystem` mounts other partitions, and `FatFileSystem` a disk such as an SD card.

### USB serial ports

Each `zephyr,cdc-acm-uart` in the devicetree is a serial port on the computer, and its `label` is the
port's name there. `usb.Start()` starts them all:

```cpp
UsbDevice usb(DEVICE_DT_GET(DT_NODELABEL(zephyr_udc0)),
    {
        .VendorId = 0x2FE3,
        .ProductId = 0x0004,
        .Manufacturer = "ZCore",
        .Product = "Example",
    });

UsbCdcAcm commands(DEVICE_DT_GET(DT_NODELABEL(commands)));

// With room for 64 bytes received and 8192 to send, rather than 512 of each.
UsbCdcAcm<64, 8192> samples(DEVICE_DT_GET(DT_NODELABEL(samples)));
```

`IsOpen` says whether a program on the computer has the port open. A member that has the usual buffers
is a `UsbCdcAcm<>`, and a function that takes a port with any buffers takes a `UsbCdcAcmBase&`. The
same goes for `Uart<>` and `UartBase&`.

### Networking

```cpp
ReturnCode SendHello()
{
    IPAddress address;
    CHECK_RETURN_CODE(NetworkInterface::GetDefault().WaitForAddress(address, TimeSpan::FromSeconds(30)));

    TcpClient client;
    CHECK_RETURN_CODE(client.Connect(IPEndPoint(IPAddress(192, 168, 1, 10), 5000)));

    return client.Write(String("Hello"));
}
```

A thread that can't wait for the other end to read uses `client.Write(data, written)`, which takes what
there's room for. `SetSendBufferSize` limits how much that is.

`TcpClient`, `TcpListener` and `WebSocketClient` take a `TlsOptions` for TLS. It's all IPv4, and
there's no DNS client.

## What's in it

A class is in the header with its name, in `src` or one of the folders in it, unless the tables
say otherwise. The comments in the headers have the details, and [the tests](tests) show most of
the classes in use. Each test's `prj.conf` is also a set of options that works, with those that the
ones in these tables depend on.

`IGpio`, `IAdc`, `IAccelerometer`, `IHash` and `ICrc` are interfaces, so an app can take one of those
and be given something else, such as a fake in a test.

### Memory and data

| Class | |
|---|---|
| `Array`, `Span`, `FixedSpan`, `Span2D` | An array, and views of one: of any length, of a length known at compile time, and of rows and columns |
| `SpanReader`, `SpanWriter` | Read or write values one after another, in either byte order |
| `BinaryPrimitives`, `MemoryMarshal` | Convert values to bytes and back, and view them as bytes |
| `SpanExtensions` | Sum, minimum, maximum, mean and standard deviation |
| `Queue`, `Pool`, `PingPongBuffer`, `Bucket` | A ring buffer, reference-counted objects from a fixed set, a double buffer, and items handed out from blocks |
| `Nullable`, `Range`, `Flags`, `SafeTuple` | A value that may be missing, limits, bit flags in an enum, and a tuple of plain values |
| `Aligned`, `Resetter`, `Deleter` | Align a value, and set a variable back or delete an object at the end of a scope |

### Text and debugging

| Class | |
|---|---|
| `String`, `StringLiteral` | Text, in `CoreString.h` |
| `StringFormatter`, `StringParser` | Format text, and read a number from it |
| `Base64` | Encoding only |
| `Utf8` | Whether text is valid UTF-8 |
| `Debug` | Formatted, colored output over RTT or `printk` |
| `Logging` | A log in a file, which can be printed after a restart. Needs `CONFIG_FILE_SYSTEM`, and `FileSystem::Mount` first |
| `Profiler`, `Performance` | How long a scope took, and how busy the CPU is. `Performance` needs `CONFIG_SCHED_THREAD_USAGE_ALL` |
| `RealTimeTransfer` | Data to and from a debugger, on an RTT channel of its own. Needs `CONFIG_USE_SEGGER_RTT` |

### Units, time and math

| Class | |
|---|---|
| `TimeSpan`, `Frequency` | Time |
| `Voltage`, `Current`, `Resistance`, `Power` | Electricity |
| `Distance`, `Velocity`, `Acceleration`, `Mass`, `Force`, `Angle` | Motion |
| `Temperature`, `TemperatureDelta`, `Illuminance`, `SignalStrength` | The rest |
| `DateTime`, `DayOfWeek` | A date and time in UTC |
| `Vector2`, `Vector3`, `Quaternion`, `Matrix` | Geometry. `Matrix` only stores its values |
| `Averager`, `FixedAverager`, `RunningAverage`, `OneEuroFilter` | Smoothing: for samples at any interval, at a fixed one, by weight, and with less lag when the value moves fast |
| `PidController` | PID control |
| `CoreMath` | Math that also works at compile time |

### Threads and the kernel

| Class | Needs | |
|---|---|---|
| `Thread` | | A thread and its stack, with up to two arguments |
| `Timer` | | Raises an event once or repeatedly |
| `Work`, `WorkQueue` | | Run a handler on the system work queue, or on a thread of the app's |
| `Mutex`, `Lock`, `Semaphore` | | `Lock` holds a mutex until the end of a scope |
| `Event` | `CONFIG_EVENTS` | Flags that threads can wait for |
| `MessageQueue`, `MemorySlab` | | Zephyr's message queues and memory slabs |
| `Task`, `TaskCompletionSource` | `CONFIG_EVENTS` | The result of an operation that's still running. Both are in `Task.h` |
| `EventHandler`, `EventHandlerDelegate` | | An event, and a view of one that can be subscribed to but not raised. Both are in `EventHandler.h` |
| `Atomic`, `CriticalSection`, `InterruptLock`, `InterruptControl` | | Keep out other threads and interrupts, or one interrupt |
| `Clock` | | Uptime and sleeping |
| `Watchdog` | `CONFIG_WATCHDOG` | Resets the SoC unless it's fed |
| `ThreadWatchdog` | `CONFIG_TASK_WDT` | Restarts the SoC when any one of several threads hangs, and says which |
| `System` | `CONFIG_REBOOT` | Restarts the SoC |
| `Bootloader` | `CONFIG_MCUBOOT_IMG_MANAGER` | Confirms an updated image to MCUboot |

### Peripherals

| Class | Needs | |
|---|---|---|
| `Gpio`, `GpioInterrupt` | `CONFIG_GPIO` | A pin, without and with an interrupt |
| `Button` | `CONFIG_GPIO` | Debounced presses, clicks, double clicks and holds |
| `GpioSplitter`, `GpioResetter` | `CONFIG_GPIO` | Drive two pins as one, and set a pin until the end of a scope |
| `Adc`, `Pwm` | `CONFIG_ADC`, `CONFIG_PWM` | An analog input and a PWM output |
| `I2CDevice`, `SpiDevice` | `CONFIG_I2C`, `CONFIG_SPI` | A device on a bus. `SpiDevice::TransferAsync` also needs `CONFIG_SPI_ASYNC` and `CONFIG_EVENTS` |
| `Uart` | `CONFIG_SERIAL`, `CONFIG_UART_INTERRUPT_DRIVEN` | A buffered serial port, as a stream |
| `UsbDevice` | `CONFIG_USB_DEVICE_STACK_NEXT` | Starts USB, with any number of serial ports |
| `UsbCdcAcm` | `CONFIG_USB_DEVICE_STACK_NEXT`, `CONFIG_USBD_CDC_ACM_CLASS` | A `Uart` over USB. `IsOpen` also needs `CONFIG_UART_LINE_CTRL` |
| `Display`, `Rgb565` | `CONFIG_DISPLAY` | A display and its pixels |
| `Accelerometer` | `CONFIG_SENSOR` | An acceleration sensor |
| `QDec` | `CONFIG_SENSOR` | A rotary encoder, on nRF's QDEC or an STM32 timer |
| `PollingSensor` | | A base class for a sensor that's read at intervals |
| `RealTimeClock` | `CONFIG_RTC` | A clock that keeps the date |
| `DataCache` | `CONFIG_CACHE_MANAGEMENT` | Keeps the data cache in step with DMA |

### Settings, streams and files

| Class | Needs | |
|---|---|---|
| `Setting`, `SettingsBase` | `CONFIG_SETTINGS` | Values kept in flash |
| `InputStream`, `OutputStream` | | What every stream is |
| `StreamReader`, `StreamWriter` | | Read or write values on any stream |
| `MemoryStream`, `NullInputStream`, `NullOutputStream` | | Streams over a buffer and over nothing |
| `BufferedOutputStream`, `BoundedInputStream`, `StreamFlusher` | | Buffer a stream, stop it after a length, and flush it at the end of a scope |
| `CrcInputStream`, `CrcOutputStream` | | Work out a CRC on the way |
| `FileSystem`, `LittleFileSystem` | `CONFIG_FILE_SYSTEM_LITTLEFS` | littlefs in a flash partition. `Format` also needs `CONFIG_FILE_SYSTEM_MKFS` |
| `FatFileSystem` | `CONFIG_FAT_FILESYSTEM_ELM` | FAT on a disk, such as an SD card |
| `StorageInputStream`, `StorageOutputStream`, `DirectoryReader` | `CONFIG_FILE_SYSTEM` | Files, and what's in a folder |

### Networking

All but the addresses need `CONFIG_NETWORKING` and `CONFIG_NET_IPV4`. The clients and the listener
also need `CONFIG_NET_SOCKETS`.

| Class | Needs | |
|---|---|---|
| `IPAddress`, `IPEndPoint` | | An address, and one with a port |
| `NetworkInterface` | | A fixed address, or DHCP with `CONFIG_NET_DHCPV4`. The time server that DHCP offers also needs `CONFIG_SNTP` |
| `TcpClient`, `TcpListener` | `CONFIG_NET_TCP` | TCP connections, as streams. `SetSendBufferSize` also needs `CONFIG_NET_CONTEXT_SNDBUF` |
| `Socket` | | What these and `UdpClient` share, and waiting for any of several |
| `UdpClient` | `CONFIG_NET_UDP` | Datagrams, with multicast and packet timestamps |
| `TlsOptions`, `TlsCredentials` | `CONFIG_NET_SOCKETS_SOCKOPT_TLS` | TLS and its certificates, in `Tls.h` |
| `WebSocketClient` | `CONFIG_NET_TCP`, `CONFIG_ENTROPY_GENERATOR` | WebSocket messages |
| `SntpClient` | `CONFIG_NET_UDP` | The time from an SNTP server |

### Bluetooth LE

The app defines its GATT service with Zephyr's macros, and these hold the characteristics' values.
They convert units, send notifications without flooding a connection, and raise an event when a
client writes. They need `CONFIG_BT_PERIPHERAL`, and the characteristics are all in
`BluetoothLECharacteristic.h`.

```cpp
BluetoothLECharacteristic<Temperature> temperature(temperatureUuid, Temperature::FromKelvin(0.1), Temperature::Zero());
BluetoothLESettingCharacteristic<float> level(levelUuid, Settings::Level);
```

Once Bluetooth is on, `BluetoothLECharacteristicBase::SetCallbacks` takes two functions of the app's.
One finds a characteristic's attribute in its GATT service. The other says when notifications have to
wait, as during a firmware update, and can be `nullptr`.

| Class | |
|---|---|
| `BluetoothLECharacteristic` | A value that the app updates, such as a reading |
| `BluetoothLESettingCharacteristic` | A `Setting`, or a value that two functions get and set |
| `BluetoothLENameCharacteristic` | The device's name. Needs `CONFIG_BT_DEVICE_NAME_DYNAMIC` |
| `BluetoothLECodec` | How each type is sent. An app can specialize it for a type of its own, as `ZCore::BluetoothLECodec<Mode>` |
| `BluetoothLEConnections` | The connections to notify, which the app fills in |
| `BluetoothLEUnit`, `BluetoothLEUnitFormat` | Bluetooth's numbers for units and formats |

### Checksums and cryptography

| Class | Needs | |
|---|---|---|
| `Crc`, `Crc8`, `Crc16`, `Crc32` | | Any CRC of 8, 16, 32 or 64 bits, in `Crc.h` |
| `Checksum` | | An 8-bit checksum |
| `Hash` | `CONFIG_CRYPTO` | SHA-224, SHA-256, SHA-384 and SHA-512 |
| `Hmac`, `Hkdf` | | HMAC and HKDF over any hash |
| `AesGcm` | `CONFIG_CRYPTO` | Authenticated encryption |
| `Sha1` | | For old protocols only |
| `CryptographicOperations` | | Compare in constant time, and wipe keys |

### Nordic only

These are in `src/Nordic`. They reach past Zephyr to Nordic's own hardware, mostly to connect one
peripheral to another without the CPU. They don't build for other chips, and each needs the nrfx
driver for what it uses, such as `CONFIG_NRFX_SAADC`.

| Class | |
|---|---|
| `InterconnectChannel` | Connects an event to a task over DPPI or PPI, in `Interconnect.h` |
| `Saadc`, `GpioTask`, `EventGenerator`, `Oscillator`, `DelayLine` | Peripherals to connect: the ADC, a pin, software, and timers |
| `UserRegisters` | One-time programmable words in the UICR, on nRF53 and nRF91 |

## Versions

ZCore is tested on Zephyr 4.3.0 and 4.5.1, and on the Zephyr in nRF Connect SDK 3.2.1. Its headers
are also compiled for the STM32N6, the i.MX RT1052 and the nRF5340.

Versions are git tags, such as `v0.1.0`, and [CHANGELOG.md](CHANGELOG.md) has what
changed in each. Until 1.0, the middle number goes up when an app may have to change its code.

## Working on it

`tests/run-native.sh` builds and runs the tests on Linux or WSL, without hardware. It fetches the
Zephyr it needs. Name some of the folders in `tests` to run only those:

```sh
tests/run-native.sh                              # all of them
tests/run-native.sh Core Kernel                  # two of them
ZEPHYR_VERSION=v4.5.1 tests/run-native.sh Gpio   # on another Zephyr
```

`tests/build-headers.sh` compiles every header for the chips above.

[AGENTS.md](AGENTS.md) says how to add to the tests, and has the rules for changes.

## License

[MIT](LICENSE)
