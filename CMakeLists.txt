cmake_minimum_required(VERSION 3.27)
project(pico_f8 C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

option(PF8_WINDOW "Build the desktop window (GLFW + WebGPU); off = headless only" ON)
option(PF8_HW_SIM "Build the Calyx + Verilator simulation tests" ON)

if (APPLE)
    enable_language(OBJC)
endif()

include(LibPNG)
if (PF8_WINDOW)
    include(WgpuNative)
    include(GLFW3)
endif()
include(RiscV)
include(Pf8Game)

# Set after the dependencies above so it applies to pico-f8's code only.
# Game code must compute identical floats on the desktop and on RISC-V:
# no fused multiply-add (docs/research/r3-riscv-core.md, section 6).
add_compile_options(
    "$<$<COMPILE_LANGUAGE:C,OBJC>:-ffp-contract=off;-Wall;-Wextra>")


enable_testing()

add_subdirectory(sdk)
add_subdirectory(refmodel)
add_subdirectory(tools)
add_subdirectory(desktop)
add_subdirectory(game)
add_subdirectory(tests)
if (PF8_HW_SIM)
    add_subdirectory(hw/sim)
    add_subdirectory(hw/gpu)
    add_subdirectory(hw/console)
    add_subdirectory(hw/video)
    add_subdirectory(hw/board)
endif()
