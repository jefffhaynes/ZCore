if(NOT CONFIG_ZCORE)
    return()
endif()

# Zephyr links this into the app, for APP_LINK_WITH_ZCORE. The rest of Zephyr doesn't get the headers, as
# names such as Semaphore.h could hide its own.
zephyr_interface_library_named(ZCore)

target_include_directories(ZCore INTERFACE
    ../src
    ../src/Units
    ../src/Streams
    ../src/Nordic
    )
