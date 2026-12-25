cmake_minimum_required(VERSION 3.20.0)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# FileSystem mounts littlefs, a module that a workspace holding only Zephyr doesn't have yet.
get_filename_component(WORKSPACE $ENV{ZEPHYR_BASE} DIRECTORY)
if(NOT EXISTS ${WORKSPACE}/modules/fs/littlefs)
    execute_process(
        COMMAND west update --narrow --fetch-opt=--depth=1 littlefs
        WORKING_DIRECTORY ${WORKSPACE}
        COMMAND_ERROR_IS_FATAL ANY
        )
endif()

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(FilesTests)

set(CORE ${CMAKE_CURRENT_LIST_DIR}/../../src)

include_directories(
    ${CORE}
    ${CORE}/Units
    ${CORE}/Streams
    )

target_sources(app PRIVATE
    src/FilesTests.cpp
    )

# Debug writes only to RTT, which native_sim lacks, so the tests supply an RTT that keeps what it's given.
target_include_directories(app PRIVATE stubs)
target_compile_definitions(app PRIVATE CONFIG_USE_SEGGER_RTT=1)
