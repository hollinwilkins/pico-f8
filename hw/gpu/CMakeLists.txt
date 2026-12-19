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

verilate_tb(gpu_tb TOP pf8_gpu
    SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/rtl/pf8_fifo.sv"
            "${CMAKE_CURRENT_SOURCE_DIR}/rtl/pf8_ram.sv"
            "${CMAKE_CURRENT_SOURCE_DIR}/rtl/pf8_gpu.sv"
            "${core_sv}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tb/gpu_tb.cpp"
    INCLUDES "${PROJECT_SOURCE_DIR}/refmodel" "${PROJECT_SOURCE_DIR}/sdk/include"
    LIBS pf8_refmodel)

# Test traces, packed by the SDK itself.
add_executable(gpu_traces tests/traces.c)
target_include_directories(gpu_traces PRIVATE "${PROJECT_SOURCE_DIR}/sdk/src")
target_link_libraries(gpu_traces PRIVATE pf8_sdk)

set(trace_dir "${CMAKE_CURRENT_BINARY_DIR}/traces")
set(trace_names flip_empty cls reset malformed
    rect rect_clip camera palette rect_random
    vram_write vram_bad vram_read
    spr glyph map draw_random costs)
set(trace_files "")
foreach(t ${trace_names})
    list(APPEND trace_files "${trace_dir}/${t}.trace")
endforeach()
add_custom_command(
    OUTPUT ${trace_files}
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${trace_dir}"
    COMMAND gpu_traces "${trace_dir}"
    DEPENDS gpu_traces
    COMMENT "Writing GPU test traces")
add_custom_target(gpu_trace_files ALL DEPENDS ${trace_files})

foreach(t ${trace_names})
    add_test(NAME gpu_${t}
        COMMAND "${gpu_tb_EXE}" "${trace_dir}/${t}.trace" -o "${CMAKE_CURRENT_BINARY_DIR}/fail_${t}")
    set_tests_properties(gpu_${t} PROPERTIES LABELS gpu)
endforeach()

# The same reads with the "CPU" reading slowly, so the read-back FIFO fills
# and the GPU has to wait for room.
add_test(NAME gpu_vram_read_slow
    COMMAND "${gpu_tb_EXE}" "${trace_dir}/vram_read.trace" -r 40 -o "${CMAKE_CURRENT_BINARY_DIR}/fail_vram_read_slow")
set_tests_properties(gpu_vram_read_slow PROPERTIES LABELS gpu)
