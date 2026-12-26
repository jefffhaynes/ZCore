cmake_minimum_required(VERSION 3.20.0)

list(APPEND ZEPHYR_EXTRA_MODULES ${CMAKE_CURRENT_LIST_DIR}/../..)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(ModuleTests)

target_sources(app PRIVATE
    src/ModuleTests.cpp
    )

# native_sim lacks RTT, so the tests supply one that counts what it's given.
target_include_directories(app PRIVATE ../Files/stubs)
target_compile_definitions(app PRIVATE CONFIG_USE_SEGGER_RTT=1)
