cmake_minimum_required(VERSION 3.20.0)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(DebugTests)

set(CORE ${CMAKE_CURRENT_LIST_DIR}/../../src)

include_directories(
    ${CORE}
    ${CORE}/Units
    ${CORE}/Streams
    )

target_sources(app PRIVATE
    src/DebugTests.cpp
    )

# Debug writes only to RTT, which native_sim lacks, so the tests supply an RTT that keeps what it's given.
target_include_directories(app PRIVATE ../Files/stubs)
target_compile_definitions(app PRIVATE CONFIG_USE_SEGGER_RTT=1)
