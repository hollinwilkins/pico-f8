# The console (M3): CV32E40P, program RAM, the cart buffer, the bus and the
# registers around the M2 GPU, simulated with Verilator. Programs for it are
# built with the xPack RISC-V GCC (cmake/RiscV.cmake).
# docs/console-hardware.md walks through the hardware; the design is in
# docs/planning/milestone3.md, section 4.
include(Calyx)
include(RiscV)
if (NOT VERILATOR OR NOT PF8_RISCV_OK)
    return()
endif()

set(core_dir "${PROJECT_SOURCE_DIR}/third_party/cv32e40p")
if (NOT EXISTS "${core_dir}/cv32e40p_fpu_manifest.flist")
    message(WARNING "Console simulation skipped: the CV32E40P submodule is missing "
                    "(run scripts/setup.sh).")
    return()
endif()

# CV32E40P's own file list, with its folder filled in and its FPU wrapper
# replaced by our copy (one line changed: see rtl/cv32e40p_fp_wrapper.sv).
file(READ "${core_dir}/cv32e40p_fpu_manifest.flist" flist)
string(REPLACE "\${DESIGN_RTL_DIR}" "${core_dir}/rtl" flist "${flist}")
string(REPLACE "${core_dir}/rtl/cv32e40p_fp_wrapper.sv"
               "${CMAKE_CURRENT_SOURCE_DIR}/rtl/cv32e40p_fp_wrapper.sv" flist "${flist}")
set(core_flist "${CMAKE_CURRENT_BINARY_DIR}/cv32e40p.f")
file(WRITE "${core_flist}" "${flist}")
string(REGEX MATCHALL "[^\n]+\\.s?v" core_files "${flist}")

verilate_tb(console_tb TOP pf8_console
    SOURCES "${core_dir}/bhv/cv32e40p_sim_clock_gate.sv"
            "${CMAKE_CURRENT_SOURCE_DIR}/rtl/pf8_ram2p.sv"
            "${CMAKE_CURRENT_SOURCE_DIR}/rtl/pf8_bus.sv"
            "${CMAKE_CURRENT_SOURCE_DIR}/rtl/pf8_mmio.sv"
            "${CMAKE_CURRENT_SOURCE_DIR}/rtl/pf8_console.sv"
            "${CMAKE_CURRENT_SOURCE_DIR}/tb/console_tb.cpp"
    ARGS -f "${core_flist}"
         # CV32E40P's code trips these style warnings; they are not errors.
         -Wno-fatal -Wno-lint -Wno-style -Wno-MULTIDRIVEN -Wno-UNOPTFLAT -Wno-BLKANDNBLK
    DEPENDS ${core_files})

add_subdirectory(tests)
