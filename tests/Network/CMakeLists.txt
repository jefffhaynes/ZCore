cmake_minimum_required(VERSION 3.20.0)

list(APPEND ZEPHYR_EXTRA_MODULES ${CMAKE_CURRENT_LIST_DIR}/../..)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(NetworkTests)

target_sources(app PRIVATE
    src/NetworkInterfaceTests.cpp
    src/SntpClientTests.cpp
    src/TcpClientTests.cpp
    src/TcpListenerTests.cpp
    src/UdpClientTests.cpp
    src/WebSocketClientTests.cpp
    src/WireDevice.c
    )
