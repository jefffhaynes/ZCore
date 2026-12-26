cmake_minimum_required(VERSION 3.20.0)

list(APPEND ZEPHYR_EXTRA_MODULES ${CMAKE_CURRENT_LIST_DIR}/../..)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(BluetoothTests)

target_include_directories(app PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/stubs
    )

target_sources(app PRIVATE
    src/BluetoothTests.cpp
    )

# There's no Bluetooth stack: the tests have the few functions of one that ZCore calls.
target_compile_definitions(app PRIVATE CONFIG_BT_MAX_CONN=2 CONFIG_BT_DEVICE_NAME_MAX=28)
