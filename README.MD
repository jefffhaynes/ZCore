# ZCore

ZCore is a C++ hardware abstraction layer for the Zephyr RTOS.  This project is extremely beta and should be used with caution.  All APIs are subject to change.

## Using it

ZCore is headers only. Add it to an app as a git submodule, put its `src`, `src/Units` and
`src/Streams` folders on the include path, and turn on C++20:

```
CONFIG_CPP=y
CONFIG_STD_CPP20=y
CONFIG_REQUIRES_FULL_LIBCPP=y
```

A class also needs the Zephyr options for what it wraps, such as `CONFIG_GPIO` for `Gpio`.

It's tested on Zephyr 4.3.0 and 4.5.1, and on the Zephyr in nRF Connect SDK 3.2.1.

## Working on it

`tests/run-native.sh` builds and runs the tests on Linux or WSL, without hardware.
[AGENTS.md](AGENTS.md) says how to add to them, and has the rules for changes.
