cmake_minimum_required(VERSION 3.20.0)

list(APPEND ZEPHYR_EXTRA_MODULES ${CMAKE_CURRENT_LIST_DIR}/../..)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(SettingsPowerCutTests)

# For starting the settings backend again, as a reset does.
target_include_directories(app PRIVATE ${ZEPHYR_BASE}/subsys/settings/include)

target_sources(app PRIVATE
    src/SettingsPowerCutTests.cpp
    )
