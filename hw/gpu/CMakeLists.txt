# The GPU (M2): Calyx core + SystemVerilog shell, simulated with Verilator
# and checked word for word against the C reference model.
# Build steps are in cmake/Calyx.cmake; docs/gpu-hardware.md walks through it.
include(Calyx)
if (NOT PF8_CALYX_OK)
    return()
endif()

set(core_sv "${CMAKE_CURRENT_BINARY_DIR}/gpu_core.sv")
calyx_to_sv("${core_sv}" "${CMAKE_CURRENT_SOURCE_DIR}/core/gpu.py"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/core/pf8cmd.py"
            "${PROJECT_SOURCE_DIR}/sdk/include/pf8g_cmd.h")

verilate_tb(gpu_tb TOP pf8_gpu_single
    SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/rtl/pf8_fifo.sv"
            "${CMAKE_CURRENT_SOURCE_DIR}/rtl/pf8_ram.sv"
            "${CMAKE_CURRENT_SOURCE_DIR}/rtl/pf8_gpu.sv"
            "${CMAKE_CURRENT_SOURCE_DIR}/rtl/pf8_gpu_single.sv"
            "${core_sv}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tb/gpu_tb.cpp"
    INCLUDES "${PROJECT_SOURCE_DIR}/refmodel" "${PROJECT_SOURCE_DIR}/sdk/include"
             "${CMAKE_CURRENT_SOURCE_DIR}/tb"
    LIBS pf8_refmodel
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tb/gpu_check.h")
# The console (hw/console) builds the same GPU into its own test bench.
add_custom_target(gpu_core_sv DEPENDS "${core_sv}")
set(PF8_GPU_CORE_SV "${core_sv}" PARENT_SCOPE)

# Test traces, packed by the SDK itself.
add_executable(gpu_traces tests/traces.c)
target_include_directories(gpu_traces PRIVATE "${PROJECT_SOURCE_DIR}/sdk/src")
target_link_libraries(gpu_traces PRIVATE pf8_sdk)

set(trace_dir "${CMAKE_CURRENT_BINARY_DIR}/traces")
set(trace_names flip_empty cls reset malformed
    rect rect_clip camera palette rect_random
    vram_write vram_bad vram_read
    spr glyph map draw_random costs)
# Random traces (P5): fuzz_1 ... fuzz_<gpu_fuzz_seeds>. The first
# gpu_fuzz_quick run on every build; the rest are labelled long and run with
# ctest -L long.
set(gpu_fuzz_seeds 100)
set(gpu_fuzz_quick 4)
set(trace_files "")
foreach(t ${trace_names})
    list(APPEND trace_files "${trace_dir}/${t}.trace")
endforeach()
foreach(seed RANGE 1 ${gpu_fuzz_seeds})
    list(APPEND trace_files "${trace_dir}/fuzz_${seed}.trace")
endforeach()
add_custom_command(
    OUTPUT ${trace_files}
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${trace_dir}"
    COMMAND gpu_traces "${trace_dir}" ${gpu_fuzz_seeds}
    DEPENDS gpu_traces
    COMMENT "Writing GPU test traces")
add_custom_target(gpu_trace_files ALL DEPENDS ${trace_files})

foreach(t ${trace_names})
    add_test(NAME gpu_${t}
        COMMAND "${gpu_tb_EXE}" "${trace_dir}/${t}.trace" -o "${CMAKE_CURRENT_BINARY_DIR}/fail_${t}")
    set_tests_properties(gpu_${t} PROPERTIES LABELS gpu)
endforeach()

foreach(seed RANGE 1 ${gpu_fuzz_seeds})
    add_test(NAME gpu_fuzz_${seed}
        COMMAND "${gpu_tb_EXE}" "${trace_dir}/fuzz_${seed}.trace" -o "${CMAKE_CURRENT_BINARY_DIR}/fail_fuzz_${seed}")
    if(seed GREATER gpu_fuzz_quick)
        set_tests_properties(gpu_fuzz_${seed} PROPERTIES LABELS "gpu;long")
    else()
        set_tests_properties(gpu_fuzz_${seed} PROPERTIES LABELS gpu)
    endif()
endforeach()

# The game (P6): M1's recorded play-through, replayed by the desktop runtime
# on the reference model, which records every command word it sends. Every
# build runs the first 120 frames; the whole play-through is labelled long
# and also checks the GPU's frames against M1's stored frame hashes. Both
# fail if a frame keeps the GPU busy longer than a 60 fps frame at 100 MHz.
set(game_log "${PROJECT_SOURCE_DIR}/tests/replays/hedgehog.log")
set(game_trace "${trace_dir}/game.trace")
set(gpu_frame_budget 1666666)
add_custom_command(
    OUTPUT "${game_trace}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${trace_dir}"
    COMMAND hedgehog --headless --replay "${game_log}" --record-trace "${game_trace}"
    DEPENDS hedgehog "${game_log}"
    COMMENT "Recording the game's GPU command trace")
add_custom_target(gpu_game_trace ALL DEPENDS "${game_trace}")
add_test(NAME gpu_game
    COMMAND "${gpu_tb_EXE}" "${game_trace}" -n 120 -b ${gpu_frame_budget}
        -o "${CMAKE_CURRENT_BINARY_DIR}/fail_game")
set_tests_properties(gpu_game PROPERTIES LABELS gpu)
add_test(NAME gpu_game_full
    COMMAND "${CMAKE_COMMAND}"
        -DTB=${gpu_tb_EXE}
        -DTRACE=${game_trace}
        -DBUDGET=${gpu_frame_budget}
        -DFRAMETOOL=$<TARGET_FILE:pf8frame>
        -DHASHES=${PROJECT_SOURCE_DIR}/tests/replays/hedgehog.hashes
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/game_full
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/game_full.cmake")
set_tests_properties(gpu_game_full PROPERTIES LABELS "gpu;long" TIMEOUT 1200)

# The same reads with the "CPU" reading slowly, so the read-back FIFO fills
# and the GPU has to wait for room.
add_test(NAME gpu_vram_read_slow
    COMMAND "${gpu_tb_EXE}" "${trace_dir}/vram_read.trace" -r 40 -o "${CMAKE_CURRENT_BINARY_DIR}/fail_vram_read_slow")
set_tests_properties(gpu_vram_read_slow PROPERTIES LABELS gpu)

# The video path (hw/video) runs the same traces through the GPU and scanout.
set(PF8_GPU_TRACE_DIR "${trace_dir}" PARENT_SCOPE)
