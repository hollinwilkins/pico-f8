# Simulation tests: Calyx designs (written in Python with calyx-py) compiled
# to SystemVerilog by the Calyx compiler, then simulated with Verilator.
find_package(Python3 COMPONENTS Interpreter)
find_program(VERILATOR verilator)
set(CALYX_ROOT "${PROJECT_SOURCE_DIR}/third_party/calyx")
set(CALYX "${CALYX_ROOT}/target/release/calyx")

if (NOT Python3_FOUND OR NOT VERILATOR OR NOT EXISTS "${CALYX}")
    message(WARNING "Simulation tests skipped: need Python 3, Verilator and the Calyx "
                    "compiler (run scripts/setup.sh).")
    return()
endif()

# calyx_to_sv(<out.sv> <design.py>): calyx-py -> .futil -> SystemVerilog
function(calyx_to_sv out py)
    get_filename_component(stem "${out}" NAME_WE)
    set(futil "${CMAKE_CURRENT_BINARY_DIR}/${stem}.futil")
    add_custom_command(
        OUTPUT "${out}"
        COMMAND "${CMAKE_COMMAND}" -E env "PYTHONPATH=${CALYX_ROOT}/calyx-py"
                "${Python3_EXECUTABLE}" "${py}" > "${futil}"
        COMMAND "${CALYX}" -l "${CALYX_ROOT}" "${futil}" -b verilog --synthesis -p external -o "${out}"
        DEPENDS "${py}"
        COMMENT "Calyx: ${stem}")
endfunction()

# verilate_tb(<name> <top.sv> <tb.cpp> <prefix>): build a Verilator test
# bench as <name>, available as ${<name>_EXE}. Verilator runs at build time
# because the SystemVerilog is itself generated at build time.
function(verilate_tb name sv tb prefix)
    set(dir "${CMAKE_CURRENT_BINARY_DIR}/${name}_obj")
    set(exe "${dir}/${name}")
    add_custom_command(
        OUTPUT "${exe}"
        COMMAND "${VERILATOR}" --cc --exe --build -j 0 --quiet
                -Wno-WIDTH -Wno-UNUSEDSIGNAL
                --top-module main --prefix ${prefix} --Mdir "${dir}" -o "${name}"
                "${sv}" "${tb}"
        DEPENDS "${sv}" "${tb}"
        COMMENT "Verilator: ${name}")
    add_custom_target(${name} ALL DEPENDS "${exe}")
    set(${name}_EXE "${exe}" PARENT_SCOPE)
endfunction()

# ---- smoke test: clear the screen, compare with the reference model -------
set(cls_sv "${CMAKE_CURRENT_BINARY_DIR}/cls.sv")
calyx_to_sv("${cls_sv}" "${CMAKE_CURRENT_SOURCE_DIR}/cls_smoke/cls.py")
verilate_tb(cls_smoke_tb "${cls_sv}" "${CMAKE_CURRENT_SOURCE_DIR}/cls_smoke/tb.cpp" Vcls)

add_executable(cls_smoke_ref cls_smoke/ref.c)
target_link_libraries(cls_smoke_ref PRIVATE pf8_refmodel)

add_test(NAME sim_cls_smoke
    COMMAND "${CMAKE_COMMAND}"
        -DTB=${cls_smoke_tb_EXE} -DREF=$<TARGET_FILE:cls_smoke_ref>
        -DFRAMETOOL=$<TARGET_FILE:pf8frame> -DCOLOUR=12
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/cls_smoke
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cls_smoke/compare.cmake")
