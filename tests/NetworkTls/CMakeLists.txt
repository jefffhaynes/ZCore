cmake_minimum_required(VERSION 3.20.0)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(NetworkTlsTests)

set(CORE ${CMAKE_CURRENT_LIST_DIR}/../../src)

include_directories(
    ${CORE}
    ${CORE}/Units
    ${CORE}/Streams
    ${CMAKE_CURRENT_LIST_DIR}/../Network/src
    )

target_sources(app PRIVATE
    src/TlsTests.cpp
    )

# An authority, and a server's certificate and key, that Zephyr publishes for its own samples.
set(CERTIFICATES ${ZEPHYR_BASE}/samples/net/sockets/http_server/src/certs)

foreach(credential ca_cert server_cert server_privkey)
    generate_inc_file_for_target(app
        ${CERTIFICATES}/${credential}.der
        ${ZEPHYR_BINARY_DIR}/include/generated/${credential}.inc
        )
endforeach()
