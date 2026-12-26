# ZCore

ZCore is a C++ hardware abstraction layer for the Zephyr RTOS.  This project is extremely beta and should be used with caution.  All APIs are subject to change.

## Using it

ZCore is headers only, and a Zephyr module. Add it to an app as a git submodule, and name its
folder in the app's `CMakeLists.txt`, before `find_package(Zephyr)`:

```cmake
list(APPEND ZEPHYR_EXTRA_MODULES ${CMAKE_CURRENT_LIST_DIR}/src/Core)
```

Then turn it on in `prj.conf`:

```
CONFIG_ZCORE=y
```

That also turns on C++20 and the full C++ library, and puts the headers on the app's include
path. For another library to use them, add `target_link_libraries(<library> PRIVATE ZCore)`.

| Option | |
|---|---|
| `CONFIG_ZCORE_DEBUG_SILENT` | Leaves `Debug`'s output out of the image |
| `CONFIG_ZCORE_EVENT_SUBSCRIBERS` | The most subscribers one `EventHandler` can have, 4 by default |

A class also needs the Zephyr options for what it wraps, such as `CONFIG_GPIO` for `Gpio`.

An app can do without the module: put `src`, `src/Units` and `src/Streams` on the include path,
set `CONFIG_CPP`, `CONFIG_STD_CPP20` and `CONFIG_REQUIRES_FULL_LIBCPP`, and define the options
above without the `CONFIG_`.

It's tested on Zephyr 4.3.0 and 4.5.1, and on the Zephyr in nRF Connect SDK 3.2.1.

Versions are git tags, such as `v0.1.0`, and [CHANGELOG.md](CHANGELOG.md) has what
changed in each. Until 1.0, the middle number goes up when an app may have to change its code.

## Working on it

`tests/run-native.sh` builds and runs the tests on Linux or WSL, without hardware.
[AGENTS.md](AGENTS.md) says how to add to them, and has the rules for changes.
