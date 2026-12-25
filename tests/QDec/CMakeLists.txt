cmake_minimum_required(VERSION 3.20.0)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(QDecTests)

set(CORE ${CMAKE_CURRENT_LIST_DIR}/../../src)

include_directories(
    ${CORE}
    ${CORE}/Units
    ${CORE}/Streams
    fakes
    )

# QDec.h picks its code by the driver in use, and native_sim has no quadrature decoder. The test has a
# device of its own that behaves as Zephyr's nRF driver does.
target_compile_definitions(app PRIVATE CONFIG_QDEC_NRFX=1)

target_sources(app PRIVATE
    src/QDecTests.cpp
    )
