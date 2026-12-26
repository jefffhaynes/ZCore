# Changelog

What an app would notice when it updates ZCore. Versions are git tags, such as `v0.1.0`.

## Unreleased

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
