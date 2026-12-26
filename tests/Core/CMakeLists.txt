cmake_minimum_required(VERSION 3.20.0)

list(APPEND ZEPHYR_EXTRA_MODULES ${CMAKE_CURRENT_LIST_DIR}/../..)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(CoreTests)

target_sources(app PRIVATE
    ${ZEPHYR_ZCORE_MODULE_DIR}/src/Testing/CoreTests.cpp
    src/Main.cpp
    )

# The same tests again, as checks that run: Span::CopyTo, Pool and others take another path when it isn't the
# compiler that evaluates them.
set(RUN_TIME ${CMAKE_CURRENT_BINARY_DIR}/run-time)
file(GLOB TESTS CONFIGURE_DEPENDS ${ZEPHYR_ZCORE_MODULE_DIR}/src/Testing/*)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${TESTS})

foreach(test ${TESTS})
    get_filename_component(name ${test} NAME)
    file(READ ${test} content)
    string(REPLACE "static_assert(" "RUN_TIME_ASSERT(" content "${content}")
    file(WRITE ${RUN_TIME}/Testing/${name} "#line 1 \"src/Testing/${name}\"\n${content}")
endforeach()

target_sources(app PRIVATE ${RUN_TIME}/Testing/CoreTests.cpp)
set_source_files_properties(${RUN_TIME}/Testing/CoreTests.cpp PROPERTIES
    COMPILE_OPTIONS "-include;${CMAKE_CURRENT_LIST_DIR}/src/RunTimeAssert.h;-iquote;${RUN_TIME}"
    )
