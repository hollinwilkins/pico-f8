# The board design's core (milestones 4 and 5): the registers the ARM side
# uses, the console's CPU and RAMs, the GPU, the display buffer and scanout,
# driven over AXI4-Lite in Verilator the way the ARM side's programs drive
# it. The Vivado build for the KV260 is build.sh, outside CMake.
# docs/video-hardware.md and docs/console-on-board.md explain it.
include(RiscV)
if (NOT PF8_GPU_CORE_SV OR NOT PF8_CORE_FLIST OR NOT PF8_RISCV_OK)
    return()   # the GPU's Calyx core, CV32E40P or the RISC-V compiler is missing
endif()

set(gpu_dir "${PROJECT_SOURCE_DIR}/hw/gpu")
set(video_dir "${PROJECT_SOURCE_DIR}/hw/video")
set(console_dir "${PROJECT_SOURCE_DIR}/hw/console")
verilate_tb(board_tb TOP pf8_board_core
    SOURCES "${gpu_dir}/rtl/pf8_fifo.sv"
            "${gpu_dir}/rtl/pf8_ram.sv"
            "${gpu_dir}/rtl/pf8_gpu.sv"
            "${PF8_GPU_CORE_SV}"
            "${video_dir}/rtl/pf8_dispbuf.sv"
            "${video_dir}/rtl/pf8_scanout.sv"
            "${console_dir}/rtl/pf8_ram2p.sv"
            "${console_dir}/rtl/pf8_bus.sv"
            "${console_dir}/rtl/pf8_mmio.sv"
            "${console_dir}/rtl/pf8_console_core.sv"
            "${CMAKE_CURRENT_SOURCE_DIR}/rtl/pf8_board_regs.sv"
            "${CMAKE_CURRENT_SOURCE_DIR}/rtl/pf8_board_core.sv"
            "${CMAKE_CURRENT_SOURCE_DIR}/tb/board_tb.cpp"
    INCLUDES "${PROJECT_SOURCE_DIR}/refmodel" "${PROJECT_SOURCE_DIR}/sdk/include" "${gpu_dir}/tb"
             "${video_dir}/tb"
    LIBS pf8_refmodel pf8_cart
    ARGS -f "${PF8_CORE_FLIST}"
         # CV32E40P's code trips these style warnings; they are not errors.
         -Wno-fatal -Wno-lint -Wno-style -Wno-MULTIDRIVEN -Wno-UNOPTFLAT -Wno-BLKANDNBLK
    DEPENDS ${PF8_CORE_FILES} "${gpu_dir}/tb/gpu_check.h" "${video_dir}/tb/video_check.h"
            "${PROJECT_SOURCE_DIR}/refmodel/pf8_palette.h")
add_dependencies(board_tb gpu_core_sv gpu_trace_files gpu_game_trace)

set(traces "${PF8_GPU_TRACE_DIR}")
# Registers, a full FIFO, the GPU held in reset, read-back, and the game's
# first 121 frames with every 20th on screen and checked.
add_test(NAME board_core COMMAND "${board_tb_EXE}" "${traces}/game.trace" "${traces}/vram_read.trace" -n 121 -c 20)
set_tests_properties(board_core PROPERTIES LABELS board)

# Milestone 5: the console on the board. Its text and exit, then the game's
# cart replayed from M1's input log for 46 frames (the first button press
# is at frame 40), every 9th frame checked on screen against the desktop's.
pf8_riscv_program(board_text_sw SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/tests/text.c")
add_test(NAME board_console COMMAND "${board_tb_EXE}" --text "${board_text_sw_BIN}"
    --cart "${PROJECT_BINARY_DIR}/game/hedgehog_console.pf8"
    --log "${PROJECT_SOURCE_DIR}/tests/replays/hedgehog.log"
    --hashes "${PROJECT_SOURCE_DIR}/tests/replays/hedgehog.hashes" -r 46 -k 9)
set_tests_properties(board_console PROPERTIES LABELS board)
