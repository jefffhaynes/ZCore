cmake_minimum_required(VERSION 3.20.0)

list(APPEND ZEPHYR_EXTRA_MODULES ${CMAKE_CURRENT_LIST_DIR}/../..)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(KernelTests)

target_sources(app PRIVATE
    src/CopyTests.cpp
    src/CryptoSessionTests.cpp
    src/EventHandlerTests.cpp
    src/EventTests.cpp
    src/InterruptLockTests.cpp
    src/MemorySlabTests.cpp
    src/MessageQueueTests.cpp
    src/MutexTests.cpp
    src/PerformanceTests.cpp
    src/PollingSensorTests.cpp
    src/SemaphoreTests.cpp
    src/ThreadTests.cpp
    src/ThreadWatchdogTests.cpp
    src/TimeHelperTests.cpp
    src/TimerStartDelay.cpp
    src/TimerTests.cpp
    src/WatchdogTests.cpp
    src/WorkTests.cpp
    )

# For TimerStartDelay.cpp.
zephyr_ld_options(-Wl,--wrap=z_impl_k_timer_start)
