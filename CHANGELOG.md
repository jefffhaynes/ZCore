# Changelog

What an app would notice when it updates ZCore. Versions are git tags, such as `v0.1.0`.

## Unreleased

- `CHECK_RETURN_CODE` can take a call, as in `CHECK_RETURN_CODE(timer.Start(period));`, and makes
  it once. It used to make a call that failed a second time. `CHECK_RETURN_CODE(rc);` works as before.

## 0.1.0 (2026-12-26)

The first tagged version, with every pull request up to 59. What changed before it is in the pull
requests.
