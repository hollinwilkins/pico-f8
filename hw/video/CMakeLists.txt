# The video path (milestone 4, P1): the GPU, the two-clock display buffer
# and scanout, simulated with Verilator with both clocks running, and the
# pictures scanout sends checked against the C reference model.
# docs/video-hardware.md explains it.
if (NOT PF8_GPU_CORE_SV)
    return()   # the GPU's Calyx core is not available (hw/gpu)
endif()

set(gpu_dir "${PROJECT_SOURCE_DIR}/hw/gpu")
verilate_tb(video_tb TOP pf8_video_sim
    SOURCES "${gpu_dir}/rtl/pf8_fifo.sv"
            "${gpu_dir}/rtl/pf8_ram.sv"
            "${gpu_dir}/rtl/pf8_gpu.sv"
            "${PF8_GPU_CORE_SV}"
            "${CMAKE_CURRENT_SOURCE_DIR}/rtl/pf8_dispbuf.sv"
            "${CMAKE_CURRENT_SOURCE_DIR}/rtl/pf8_scanout.sv"
            "${CMAKE_CURRENT_SOURCE_DIR}/tb/pf8_video_sim.sv"
            "${CMAKE_CURRENT_SOURCE_DIR}/tb/video_tb.cpp"
    INCLUDES "${PROJECT_SOURCE_DIR}/refmodel" "${PROJECT_SOURCE_DIR}/sdk/include" "${gpu_dir}/tb"
    LIBS pf8_refmodel
    DEPENDS "${gpu_dir}/tb/gpu_check.h" "${PROJECT_SOURCE_DIR}/refmodel/pf8_palette.h")
add_dependencies(video_tb gpu_core_sv gpu_trace_files gpu_game_trace)

set(traces "${PF8_GPU_TRACE_DIR}")
set(game "${traces}/game.trace")

# video_test(<name> <trace> [video_tb options...])
function(video_test name trace)
    add_test(NAME video_${name}
        COMMAND "${video_tb_EXE}" "${trace}" ${ARGN} -o "${CMAKE_CURRENT_BINARY_DIR}/fail_${name}")
    set_tests_properties(video_${name} PROPERTIES LABELS video)
endfunction()

# Timing and the picture, frame by frame, for traces that use every kind
# of drawing and the display palette.
foreach(t cls palette rect spr glyph map draw_random)
    video_test(${t} "${traces}/${t}.trace")
endforeach()
# The game: its first frames, then frames 0, 60 and 120.
video_test(game_start "${game}" -n 3)
video_test(game_120 "${game}" -n 121 -c 60)
# Video off: timing goes on, the picture is black.
video_test(off "${traces}/rect.trace" -0)
# The pixel clock a little faster and slower than 74.25 MHz against 100.
video_test(clock_fast "${game}" -n 2 -p 780)
video_test(clock_slow "${game}" -n 2 -p 820)
# No tearing: FLIPs land anywhere in the picture; every picture must be one
# whole frame.
video_test(no_tears "${game}" -F 6)
# The same, with every FLIP held until line 675 so its copy straddles the
# end of the picture (line 680), where the buffers swap. Every frame of the
# cls trace fills the screen with a new colour, so any mix of two frames
# shows.
video_test(no_tears_swap "${traces}/cls.trace" -F 8 -L 675)
# And with every FLIP finished well before the end of the picture, so the
# swap happens at once: the last line of the picture must still be the old
# frame's.
video_test(no_tears_end "${traces}/cls.trace" -F 8 -L 600)
