# The console (M3): CV32E40P, program RAM, the cart buffer, the bus and the
# registers around the M2 GPU, simulated with Verilator. Programs for it are
# built with the xPack RISC-V GCC (cmake/RiscV.cmake).
# docs/console-hardware.md walks through the hardware; the design is in
# docs/planning/milestone3.md, section 4.
include(Calyx)
include(RiscV)
if (NOT PF8_CALYX_OK OR NOT PF8_RISCV_OK OR NOT PF8_GPU_CORE_SV)
    return()
endif()

set(core_dir "${PROJECT_SOURCE_DIR}/third_party/cv32e40p")
if (NOT EXISTS "${core_dir}/cv32e40p_fpu_manifest.flist")
    message(WARNING "Console simulation skipped: the CV32E40P submodule is missing "
                    "(run scripts/setup.sh).")
    return()
endif()

# CV32E40P's own file list, with its folder filled in, its FPU wrapper
# replaced by our copy (one line changed: see rtl/cv32e40p_fp_wrapper.sv),
# and its simulation clock gate (bhv/) replaced by ours, which is no gate
# (rtl/cv32e40p_clock_gate.sv). The FPGA build reads the same list.
file(READ "${core_dir}/cv32e40p_fpu_manifest.flist" flist)
string(REPLACE "\${DESIGN_RTL_DIR}" "${core_dir}/rtl" flist "${flist}")
string(REPLACE "${core_dir}/rtl/cv32e40p_fp_wrapper.sv"
               "${CMAKE_CURRENT_SOURCE_DIR}/rtl/cv32e40p_fp_wrapper.sv" flist "${flist}")
string(REPLACE "${core_dir}/rtl/../bhv/cv32e40p_sim_clock_gate.sv"
               "${CMAKE_CURRENT_SOURCE_DIR}/rtl/cv32e40p_clock_gate.sv" flist "${flist}")
if (NOT flist MATCHES "rtl/cv32e40p_clock_gate.sv")
    message(FATAL_ERROR "the core's file list has changed: the clock gate was not replaced")
endif()
set(core_flist "${CMAKE_CURRENT_BINARY_DIR}/cv32e40p.f")
file(WRITE "${core_flist}" "${flist}")
string(REGEX MATCHALL "[^\n]+\\.s?v" core_files "${flist}")
# The board design (hw/board) builds the console core into its bench too.
set(PF8_CORE_FLIST "${core_flist}" CACHE INTERNAL "CV32E40P's file list, for Verilator")
set(PF8_CORE_FILES "${core_files}" CACHE INTERNAL "CV32E40P's sources")

set(gpu_dir "${PROJECT_SOURCE_DIR}/hw/gpu")
verilate_tb(console_tb TOP pf8_console
    SOURCES "${gpu_dir}/rtl/pf8_fifo.sv"
            "${gpu_dir}/rtl/pf8_ram.sv"
            "${gpu_dir}/rtl/pf8_gpu.sv"
            "${gpu_dir}/rtl/pf8_gpu_single.sv"
            "${PF8_GPU_CORE_SV}"
            "${CMAKE_CURRENT_SOURCE_DIR}/rtl/pf8_ram2p.sv"
            "${CMAKE_CURRENT_SOURCE_DIR}/rtl/pf8_bus.sv"
            "${CMAKE_CURRENT_SOURCE_DIR}/rtl/pf8_mmio.sv"
            "${CMAKE_CURRENT_SOURCE_DIR}/rtl/pf8_console_core.sv"
            "${CMAKE_CURRENT_SOURCE_DIR}/rtl/pf8_console.sv"
            "${CMAKE_CURRENT_SOURCE_DIR}/tb/console_tb.cpp"
    INCLUDES "${PROJECT_SOURCE_DIR}/refmodel" "${PROJECT_SOURCE_DIR}/sdk/include" "${gpu_dir}/tb"
    LIBS pf8_refmodel pf8_cart
    ARGS -f "${core_flist}"
         # CV32E40P's code trips these style warnings; they are not errors.
         -Wno-fatal -Wno-lint -Wno-style -Wno-MULTIDRIVEN -Wno-UNOPTFLAT -Wno-BLKANDNBLK
    DEPENDS ${core_files} "${gpu_dir}/tb/gpu_check.h")
add_dependencies(console_tb gpu_core_sv)   # the GPU's Calyx core is generated in hw/gpu

add_subdirectory(tests)
