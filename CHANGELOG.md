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
