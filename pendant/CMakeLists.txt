cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(screwsync_pendant)

target_sources(app PRIVATE
    src/main.cpp
)

target_compile_options(app PRIVATE -Werror)
