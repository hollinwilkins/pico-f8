# The board design's core (milestone 4, P2): the registers the ARM side
# uses, the GPU, the display buffer and scanout, driven over AXI4-Lite in
# Verilator the way the ARM side's programs drive it. The Vivado build for
# the KV260 is build.sh, outside CMake. docs/video-hardware.md explains it.
if (NOT PF8_GPU_CORE_SV)
    return()   # the GPU's Calyx core is not available (hw/gpu)
endif()

set(gpu_dir "${PROJECT_SOURCE_DIR}/hw/gpu")
set(video_dir "${PROJECT_SOURCE_DIR}/hw/video")
verilate_tb(board_tb TOP pf8_board_core
    SOURCES "${gpu_dir}/rtl/pf8_fifo.sv"
            "${gpu_dir}/rtl/pf8_ram.sv"
            "${gpu_dir}/rtl/pf8_gpu.sv"
            "${PF8_GPU_CORE_SV}"
            "${video_dir}/rtl/pf8_dispbuf.sv"
            "${video_dir}/rtl/pf8_scanout.sv"
            "${CMAKE_CURRENT_SOURCE_DIR}/rtl/pf8_board_regs.sv"
            "${CMAKE_CURRENT_SOURCE_DIR}/rtl/pf8_board_core.sv"
            "${CMAKE_CURRENT_SOURCE_DIR}/tb/board_tb.cpp"
    INCLUDES "${PROJECT_SOURCE_DIR}/refmodel" "${PROJECT_SOURCE_DIR}/sdk/include" "${gpu_dir}/tb"
             "${video_dir}/tb"
    LIBS pf8_refmodel
    DEPENDS "${gpu_dir}/tb/gpu_check.h" "${video_dir}/tb/video_check.h"
            "${PROJECT_SOURCE_DIR}/refmodel/pf8_palette.h")
add_dependencies(board_tb gpu_core_sv gpu_trace_files gpu_game_trace)

set(traces "${PF8_GPU_TRACE_DIR}")
# Registers, a full FIFO, the GPU held in reset, read-back, and the game's
# first 121 frames with every 20th on screen and checked.
add_test(NAME board_core COMMAND "${board_tb_EXE}" "${traces}/game.trace" "${traces}/vram_read.trace" -n 121 -c 20)
set_tests_properties(board_core PROPERTIES LABELS board)
