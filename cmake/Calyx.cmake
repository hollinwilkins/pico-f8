# Build steps for hardware written in Calyx and simulated with Verilator:
#
#   calyx-py design (.py) -> Calyx (.futil) -> SystemVerilog (.sv)
#   SystemVerilog + C++ test bench -> Verilator -> simulation program
#
# Sets PF8_CALYX_OK when Python 3, Verilator and the Calyx compiler (built by
# scripts/setup.sh) are all present.
find_package(Python3 COMPONENTS Interpreter)
find_program(VERILATOR verilator)
set(CALYX_ROOT "${PROJECT_SOURCE_DIR}/third_party/calyx")
set(CALYX "${CALYX_ROOT}/target/release/calyx")

if (Python3_FOUND AND VERILATOR AND EXISTS "${CALYX}")
    set(PF8_CALYX_OK TRUE)
else()
    set(PF8_CALYX_OK FALSE)
    message(WARNING "Hardware simulation skipped: needs Python 3, Verilator and the "
                    "Calyx compiler (run scripts/setup.sh).")
endif()

# calyx_to_sv(<out.sv> <design.py> [DEPENDS files...]): run the calyx-py
# design to get Calyx, then compile it to SystemVerilog. Memories marked
# external become ports on the top component ("-p external").
function(calyx_to_sv out py)
    cmake_parse_arguments(ARG "" "" "DEPENDS" ${ARGN})
    get_filename_component(stem "${out}" NAME_WE)
    set(futil "${CMAKE_CURRENT_BINARY_DIR}/${stem}.futil")
    add_custom_command(
        OUTPUT "${out}"
        COMMAND "${CMAKE_COMMAND}" -E env "PYTHONPATH=${CALYX_ROOT}/calyx-py"
                "${Python3_EXECUTABLE}" "${py}" > "${futil}"
        COMMAND "${CALYX}" -l "${CALYX_ROOT}" "${futil}" -b verilog --synthesis -p external -o "${out}"
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/cmake/check_calyx_sv.py" "${out}"
        DEPENDS "${py}" ${ARG_DEPENDS} "${PROJECT_SOURCE_DIR}/cmake/check_calyx_sv.py"
        COMMENT "Calyx: ${stem}")
endfunction()

# verilate_tb(<name> TOP <module> SOURCES <.sv and .cpp files...>
#             [PREFIX <class>] [INCLUDES dirs...] [LIBS targets...]
#             [ARGS verilator-args...] [DEPENDS files...])
# Builds a Verilator test bench program called <name>; its path is left in
# ${<name>_EXE}. Verilator runs at build time because the SystemVerilog is
# itself generated at build time. PREFIX names the generated C++ class
# (default V<top>). LIBS are CMake library targets (C) linked into the program.
# ARGS go to Verilator as they are (for example -f <file list> or -G<param>);
# DEPENDS are more files that should trigger a rebuild, such as a file list's
# contents.
function(verilate_tb name)
    cmake_parse_arguments(ARG "" "TOP;PREFIX" "SOURCES;INCLUDES;LIBS;ARGS;DEPENDS" ${ARGN})
    if (NOT ARG_PREFIX)
        set(ARG_PREFIX "V${ARG_TOP}")
    endif()
    set(dir "${CMAKE_CURRENT_BINARY_DIR}/${name}_obj")
    set(exe "${dir}/${name}")
    set(cflags "-O2")
    foreach(inc ${ARG_INCLUDES})
        string(APPEND cflags " -I${inc}")
    endforeach()
    set(libs "")
    foreach(lib ${ARG_LIBS})
        list(APPEND libs "$<TARGET_FILE:${lib}>")
    endforeach()
    add_custom_command(
        OUTPUT "${exe}"
        COMMAND "${VERILATOR}" --cc --exe --build -j 0 --quiet -O3
                -Wno-WIDTH -Wno-UNUSEDSIGNAL -Wno-PINMISSING
                --top-module ${ARG_TOP} --prefix ${ARG_PREFIX} --Mdir "${dir}" -o "${name}"
                -CFLAGS "${cflags}"
                ${ARG_ARGS} ${ARG_SOURCES} ${libs}
        DEPENDS ${ARG_SOURCES} ${ARG_LIBS} ${ARG_DEPENDS}
        COMMENT "Verilator: ${name}")
    add_custom_target(${name} ALL DEPENDS "${exe}")
    set(${name}_EXE "${exe}" PARENT_SCOPE)
endfunction()
