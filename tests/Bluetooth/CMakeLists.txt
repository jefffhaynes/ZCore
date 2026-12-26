cmake_minimum_required(VERSION 3.20.0)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(BluetoothTests)

set(CORE ${CMAKE_CURRENT_LIST_DIR}/../../src)

include_directories(
    ${CMAKE_CURRENT_LIST_DIR}/stubs
    ${CORE}
    ${CORE}/Units
    ${CORE}/Streams
    )

target_sources(app PRIVATE
    src/BluetoothTests.cpp
    )

# There's no Bluetooth stack: the tests have the few functions of one that ZCore calls.
target_compile_definitions(app PRIVATE CONFIG_BT_MAX_CONN=2 CONFIG_BT_DEVICE_NAME_MAX=28)
