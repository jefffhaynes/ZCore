# Changelog

What an app would notice when it updates ZCore. Versions are git tags, such as `v0.1.0`.

## Unreleased

- `Utf8::IsValid` says whether text, or bytes, are valid UTF-8.

## 0.3.1 (2026-12-26)

- The settings' auto-save no longer waits for another setting's save when it has nothing to save itself, so
  a slow save doesn't hold up the system work queue.

## 0.3.0 (2026-12-26)

- Everything is now in the namespace `ZCore`, so its names can't clash with an app's. Macros such as
  `CHECK_RETURN_CODE` are used as before. Add `using namespace ZCore;` after the includes in each of the
  app's files, or do them all at once with a header that the compiler includes first (`-include`):

  ```cpp
  namespace ZCore
  {
  }

  using namespace ZCore;
  ```

  Two things have to name it even then: a declaration of a ZCore class without its header, as in
  `namespace ZCore { class Timer; }`, and a specialization, as in
  `template<> struct ZCore::BluetoothLECodec<Mode>`.
- `Timer()` and `GpioInterrupt(spec)` now run their handlers on the system work queue. Pass
  `HandlerContext::Interrupt` where a handler has to run in the interrupt. 0.2.0 warns about each one
  that doesn't say, except where the standard library makes it, as in
  `std::optional<GpioInterrupt> pin(std::in_place, spec)`.
- `TimerOptions` and `GpioInterrupt`'s `bool` are deprecated, and still work. Leave out
  `TimerOptions::Scheduled` and `true`, and replace `TimerOptions::None` and `false` with
  `HandlerContext::Interrupt`.
- `QDec` takes a `HandlerContext`. `QDec(device)` is deprecated because it doesn't say. Its handlers
  still run in an interrupt, but in a later version they'll run on the system work queue.
  `QDecOptions` works as before.
- `BluetoothLECharacteristicBase::SetFindAttributeCallback` is now `SetCallbacks`, which also takes a
  function that says when notifications have to wait. ZCore no longer includes an app's
  `ImageManager.h` for that. Pass `ImageManager::IsUpdating` if you have one, or `nullptr`.
- `BluetoothLESettingCharacteristic` can take a `Setting`, in place of two functions.
- An app can add a type for its characteristics by specializing `BluetoothLECodec`.
- The headers for Nordic's chips alone are now in `src/Nordic`: `Saadc.h`, `GpioTask.h`,
  `DelayLine.h`, `Oscillator.h`, `Interconnect.h`, `EventGenerator.h`, `UserRegisters.h`,
  `EventAddress.h` and `TaskAddress.h`. With the module nothing changes. An app that puts ZCore's
  folders on its include path itself adds `src/Nordic` to them.
- `Take` and `Skip` on a const `Span` give a `Span<const T>`, and `Slice` on a const `Span2D` a
  `Span2D<const T>`, so the data can't be changed through them. Where that's wanted, make the span one
  that isn't const.
- `Uart` and `UsbCdcAcm` take the sizes of their buffers, as in `Uart<2048>` or `UsbCdcAcm<64, 8192>`:
  first for what's received, then for what's sent. They're still 512 bytes unless you say. A variable
  such as `Uart uart(device);` works as before. Anywhere else, such as a member or a base class,
  `Uart` is now `Uart<>` and `UsbCdcAcm` is `UsbCdcAcm<>`. A pointer or a reference to one with any
  buffers is a `UartBase` or a `UsbCdcAcmBase`.
- `UsbDevice` starts USB with any number of serial ports, each with a name of its own.
- `UsbCdcAcm::IsOpen` says whether a program on the computer has the port open, even after the cable
  is pulled. It needs `CONFIG_UART_LINE_CTRL`. An app that starts USB without `UsbDevice` has to pass
  the USB stack's messages to `UsbCdcAcmBase::OnMessage`.
- `TcpClient::Write(data, written)` takes what there's room for and doesn't wait for the other end to
  read. `TcpClient::SetSendBufferSize` limits how much can be queued. It needs
  `CONFIG_NET_CONTEXT_SNDBUF`.
- `Queue::GetCapacity` gives the size of the queue's buffer.
- A setting takes 68 bytes less RAM. A class derived from `SettingBase` that's throttled now has its
  value read when it's saved, not when it's set. Override `CopyValue` if what it saves isn't what's at
  `GetValuePointer()`.
- A `Setting` of several values can take 252 bytes, where it used to be 60. Those already stored still load.
  Saving one copies it to the stack, which for a throttled one is the system work queue's. A class derived
  from `SettingBase` can have a throttled value of over 64 bytes if it overrides `SaveValue`.
- `I2CDevice` can have register addresses of two bytes, with `I2CRegisterWidth::TwoBytes`. A register write
  can be any length. Over 32 bytes with the address, nRF's TWIM needs a `zephyr,concat-buf-size` in the
  devicetree that holds it all.
- `NetworkInterface::GetTimeServer` and `TryGetTimeServer` give the time server that DHCP offered. They need
  `CONFIG_SNTP`, as Zephyr doesn't ask for one without it.
- `FileSystem::GetLength` gives `NotFound` for a folder. It used to give `Success` and a length of 0.
- Named options take the place of `true` and `false`. The old forms still work, but are deprecated and
  will go in a later version. The compiler lists each one:

  | Before | After |
  |---|---|
  | `Setting<float>(key, value, range, true)` | `Setting<float>(key, value, range, SaveMode::Throttled)` |
  | `event.Wait(false, flags, set, timeout)` | `event.Wait(flags, set, timeout)` |
  | `event.Wait(true, flags, timeout)` | `event.Wait(flags, timeout, EventReset::BeforeWait)` |
  | `characteristic.Update(value, nullptr, true)` | `characteristic.Update(value, UpdateMode::Force)` |
  | `device.Write(buffer, false)` on an `I2CDevice` | `device.Write(buffer, I2CStop::Omit)` |
  | `interface.WaitForAddress(address, timeout, true)` | `interface.WaitForAddress(address, timeout, LinkLocalAddress::Accept)` |

  `Event` still takes the old order only from a `bool`. If you pass 0 or 1, change it first, as it can now
  be taken for the flags.
- `IAdc::Sample` is now `SampleRaw`, `SampleRatio` or `SampleVoltage`, so changing a variable's type can't
  change what's measured. `Sample` is deprecated. A class of your own that implements `IAdc` has to
  rename its three functions.
- A class derived from `BluetoothLEValueCharacteristic` that overrides `Send` takes an `UpdateMode` in
  place of the `bool`.
- A second `Start`, `Initialize` or `Gpio::Configure` returns `Success` and changes nothing. It used to be an
  error for `Gpio`, `WorkQueue`, `TcpListener`, `Button`, `ThreadWatchdog`, `EventGenerator` and
  `DelayLine`. If its arguments aren't the same again, such as another direction, it gives `InvalidState`.
  `Timer` still starts over with the new period, and a `Thread` that's running still gives `InvalidState`.
- `MessageQueue::Put` and `Get` without a timeout now wait forever, as `Mutex`, `Semaphore` and `Event` do. They
  used not to wait at all. The compiler can't tell you, so check each one: pass `TimeSpan::Zero()` where it
  mustn't wait, as when polling, or in an interrupt.
- `IGpio` has a virtual destructor. That adds about 500 bytes of flash to an app with nothing else that
  links `free`.

## 0.2.0 (2026-12-26)

- `CHECK_RETURN_CODE` can take a call, as in `CHECK_RETURN_CODE(timer.Start(period));`, and makes
  it once. It used to make a call that failed a second time. `CHECK_RETURN_CODE(rc);` works as before.
- `Timer` and `GpioInterrupt` take a `HandlerContext`, which says where their handlers run:
  `HandlerContext::Interrupt` or `HandlerContext::SystemWorkQueue`. `Timer()` and
  `GpioInterrupt(spec)` are deprecated because they don't say. Their handlers still run in an
  interrupt, but in a later version they'll run on the system work queue. Where the compiler warns,
  pass `HandlerContext::Interrupt` to keep what you have. `TimerOptions` and
  `GpioInterrupt(spec, true)` work as before.

## 0.1.0 (2026-12-26)

The first tagged version, with every pull request up to 59. What changed before it is in the pull
requests.
