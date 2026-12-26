# Changelog

What an app would notice when it updates ZCore. Versions are git tags, such as `v0.1.0`.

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
