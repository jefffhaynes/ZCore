# ZCore: guidance for agents

ZCore is a generic C++20 layer over Zephyr. Several apps share it as a git submodule.

## Wrap Zephyr's APIs

ZCore wraps Zephyr's APIs, as far as they go. Write a class against a Zephyr driver or
subsystem API, not a peripheral's registers or a vendor's HAL. It then works on any SoC
Zephyr has a driver for, and can be tested on native_sim.

- Where Zephyr has no driver for some hardware an app needs, write one out of tree, in
  the app's own Zephyr module, against the API the ZCore class wraps. `AesGcm` wraps
  Zephyr's crypto API, for instance, and the STM32N6's CRYP has its driver in the app
  that needed it.
- Only where Zephyr has no API at all should ZCore reach past it. Keep that part as small
  as possible, and `#error` on SoCs it doesn't support. What only Nordic's chips have goes in
  `src/Nordic`.

Some older code here reaches past Zephyr; don't take it as the pattern.

## Take options from Kconfig

ZCore is a Zephyr module: `zephyr/` has its options and puts its headers on an app's include
path. Some apps name its folders themselves instead, so both have to work.

- Put an option in `zephyr/Kconfig`, and give the code a default for when it isn't defined.
- Tests use the module, except for `tests/Headers`, which uses the folders.

## Put everything in the ZCore namespace

- A header's code goes in `namespace ZCore`, without another level of indentation. It's one namespace for
  all of ZCore, `src/Nordic` included.
- Only includes, macros and specializations of the standard library's templates stay outside. A macro names
  ZCore's types in full, as in `::ZCore::ReturnCode`.
- Include the header that declares a Zephyr struct before using it. A `struct device*` that comes first
  declares a new type, `ZCore::device`.
- The tests in `src/Testing` are in the namespace too. Those in `tests` say `using namespace ZCore;`.

## Don't strip what looks unused

ZCore is a supporting library, and projects you can't see use it. Don't remove functionality
because you can't trace it to one. Fixing bugs and improving interfaces is welcome, even where
callers have to change.

## Keep objects for as long as the program runs

The kernel, a driver or an event keeps a pointer to an object that's been started or
initialized, and to whatever has subscribed. Most classes don't take theirs back, so once
one is in use, keep it, and its subscribers, until the program ends.

- `Timer`, `Work`, `GpioInterrupt`, `Button`, `Uart` and `QDec` can be destroyed, though
  not by their own handlers, and a `Thread` once it's been joined. A `PollingSensor` can
  if its own class's destructor calls `StopSync`.
- Leave the rest as they are until something has to destroy one.
- A class that something else keeps a pointer to can't be copied or moved. Delete those
  operations, and add it to `tests/Kernel/src/CopyTests.cpp`.

## Start and wait in one way

- A second `Start` or `Initialize` returns `Success` and changes nothing. If its arguments aren't the same again,
  it gives `InvalidState`, so that nothing asked for is ignored without a sign. A class that has to do something
  else, as `Timer` and `Thread` do, says so in a comment.
- A stop that has nothing to stop is a `Success`.
- A wait with no timeout waits forever. A stream's waits for a second.

## Favor safe memory operations

Changes here should heavily favor operations that are checked, or that can't go out of
range at all, over C-style array indexing and pointer arithmetic. That holds even where
an index is plainly in range today: the next edit may not keep it so.

Prefer, roughly in this order:

- A range-for, or `CopyTo`, where every element is visited. The standard's range
  algorithms (`std::ranges::all_of`, `std::ranges::find`) take a `Span`, a `FixedSpan`
  or an `Array` as it is.
- `Take` and `Skip` to narrow a view. They clamp rather than fail.
- `SpanWriter` and `SpanReader` for sequential access, including multi-byte values in
  either byte order. `SpanWriter<char>` builds text.
- `Get<Index>()` and `Set<Index>()` on `Array` and `FixedSpan` where the index is a
  constant. They're checked at compile time.
- `Get`, `Set`, `TryGet`, `TrySet` and `TryCompare` where the index is computed.
- `FixedSpan<T, N>::FromArray` to wrap a C array, its length checked at compile time.
- Computing a value instead of looking it up, where that's as clear (`Base64::ToSymbol`).

Avoid:

- `operator[]`, on C arrays and on `Array`, `FixedSpan` and `Span` alike.
- Pointer arithmetic, and indexing through `GetData()`. `GetData()` is only for handing
  a buffer to a C API.
- Stepping an iterator by hand (`begin() + n`, `begin()[n]`). An iterator has those
  operators for the standard's algorithms.
- `memcpy`, `memset`, `strlen` and the other C memory and string functions.
- `reinterpret_cast` over a buffer, outside the helpers that exist for it (`AsBytes`,
  `AsConstBytes`, `MemoryMarshal`).

Where one of these is truly needed, such as filling a C API's own structure, keep it to
the smallest scope and say why in a comment. Some older code here still indexes; don't
take it as the pattern.

## Test every change

- A test that needs no kernel is a `static_assert` in `src/Testing`, in a header that
  `CoreTests.cpp` includes. `tests/Core` builds them, and runs each one as well.
- The rest use ztest on native_sim, in a folder of `tests/` for each area.
- `tests/run-native.sh` runs every folder, or the ones named. Where pip can't install
  Zephyr's Python packages, run it from a virtual environment.
- All of them have to pass on Zephyr 4.3.0, which is the default, on 4.5.1
  (`ZEPHYR_VERSION=v4.5.1`), and on nRF Connect SDK 3.2.1 (`ZEPHYR_VERSION=ncs-v3.2.1`).
- `prj.conf` can't name an option that one of those versions lacks. Give it a default in the
  folder's `Kconfig`, as `tests/NetworkTls` does.
- A header has to compile when it's the only one included.

## Keep the changelog

- Add a line under Unreleased in `CHANGELOG.md` for a change an app would notice. If callers have
  to change their code, say how.
- To make a version, give Unreleased its number and date, then tag that commit on `main`, as in
  `v0.2.0`. Until 1.0, raise the middle number if callers may have to change their code, and the
  last one otherwise.

## Keep comments few and short

Write a comment only for what the code can't say: why a line is needed, or what a caller
would get wrong without it. One line is usually enough, and two is nearly always.

- Don't describe what the code does, list the return codes, or explain a deleted copy
  constructor.
- Put how a change behaves, what it fixes and how it was tested in the pull request's
  description.
- A comment has to make sense to someone who never saw the conversation or the pull
  request behind it.
