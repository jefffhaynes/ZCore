cmake_minimum_required(VERSION 3.20.0)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Otherwise a header that fails with GCC 14 keeps the ones after it from being compiled.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(HeaderTests)

set(CORE ${CMAKE_CURRENT_LIST_DIR}/../../src)

include_directories(
    ${CORE}
    ${CORE}/Units
    ${CORE}/Streams
    ${CORE}/Nordic
    )

file(GLOB_RECURSE HEADERS RELATIVE ${CORE} CONFIGURE_DEPENDS ${CORE}/*.h)

# Headers for what only some of the boards have.
if(NOT CONFIG_BT)
    list(REMOVE_ITEM HEADERS BluetoothLECharacteristic.h BluetoothLEConnections.h)
endif()

if(NOT CONFIG_HAS_NRFX)
    list(FILTER HEADERS EXCLUDE REGEX "^Nordic/")
endif()

if(NOT CONFIG_NET_SOCKETS_SOCKOPT_TLS)
    list(REMOVE_ITEM HEADERS Tls.h)
endif()

if(NOT CONFIG_QDEC_NRFX AND NOT CONFIG_QDEC_STM32)
    list(REMOVE_ITEM HEADERS QDec.h)
endif()

if(NOT CONFIG_USE_SEGGER_RTT)
    list(REMOVE_ITEM HEADERS DebugColors.h RealTimeTransfer.h)
endif()

# Each header in a file of its own, so it can't lean on what another includes, and twice, so a missing
# include guard shows.
foreach(header ${HEADERS})
    set(source ${CMAKE_CURRENT_BINARY_DIR}/headers/${header}.cpp)
    file(CONFIGURE OUTPUT ${source} CONTENT "#include \"${header}\"\n#include \"${header}\"\n")
    target_sources(app PRIVATE ${source})
endforeach()

# An app can have a type of its own with the name of any header's.
set(names)
set(includes)
foreach(header ${HEADERS})
    get_filename_component(name ${header} NAME_WE)
    string(APPEND names "struct ${name} { int AppsOwn; };\n")
    string(APPEND includes "#include \"${header}\"\n")
endforeach()
set(source ${CMAKE_CURRENT_BINARY_DIR}/AppNames.cpp)
file(CONFIGURE OUTPUT ${source} CONTENT "${names}${includes}")
target_sources(app PRIVATE ${source})

target_sources(app PRIVATE src/Main.cpp)
target_sources_ifdef(CONFIG_NRFX_SAADC app PRIVATE src/Saadc.cpp)
