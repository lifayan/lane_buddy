cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(bringup)

file(GLOB app_sources src/*.c src/checks/*.c src/logic/*.c)
target_sources(app PRIVATE ${app_sources})
target_include_directories(app PRIVATE src src/logic)

# The swim analysis library (plain C11), run live while recording (src/swim_run.c).
set(reporting ${CMAKE_CURRENT_SOURCE_DIR}/../../reporting/src)
file(GLOB swim_sources ${reporting}/*.c)
target_sources(app PRIVATE ${swim_sources})
target_include_directories(app PRIVATE ${reporting})
