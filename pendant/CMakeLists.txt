cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(screwsync_pendant)

target_sources(app PRIVATE
    src/main.cpp
    src/Io.cpp
    src/LinkUart.cpp
    ../main/lib/PendantLink/PendantLink.cpp
    ../main/lib/QuadDecoder/QuadDecoder.cpp
)

target_include_directories(app PRIVATE
    ../main/lib/PendantLink
    ../main/lib/QuadDecoder
    ../main/lib/Switches
)

target_compile_options(app PRIVATE -Werror)
