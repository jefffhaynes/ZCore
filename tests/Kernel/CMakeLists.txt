cmake_minimum_required(VERSION 3.20.0)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(KernelTests)

set(CORE ${CMAKE_CURRENT_LIST_DIR}/../../src)

include_directories(
    ${CORE}
    ${CORE}/Units
    ${CORE}/Streams
    )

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
