# Building programs for the console's CPU (CV32E40P, RV32IMF) with the
# pinned xPack GCC that scripts/setup.sh downloads into .tools/.
#
# Sets PF8_RISCV_OK when the compiler is present, and provides
#
#   pf8_riscv_program(<name> SOURCES <files> [INCLUDES <dirs>] [LDFLAGS <flags>])
#
# which builds <name>.elf and <name>.bin (the flat image the loader puts in
# program RAM) in the current build folder, linked with the console SDK's
# crt0.S, link.ld and mem.c and no C library (docs/research/r7-console-cpu.md,
# section 6). Sets <name>_BIN and <name>_ELF in the caller's scope.
set(PF8_RISCV_PREFIX
    "${PROJECT_SOURCE_DIR}/.tools/xpack-riscv-none-elf-gcc-15.2.0-1/bin/riscv-none-elf-"
    CACHE FILEPATH "Path and prefix of the RISC-V GCC tools")
if (EXISTS "${PF8_RISCV_PREFIX}gcc")
    set(PF8_RISCV_OK TRUE)
else()
    set(PF8_RISCV_OK FALSE)
    message(WARNING "Console builds skipped: no RISC-V GCC at ${PF8_RISCV_PREFIX}gcc "
                    "(run scripts/setup.sh).")
endif()

# The same flags as the desktop where floats are concerned: -ffp-contract=off
# keeps a * b + c as two roundings on both (research R3, section 6).
set(PF8_RISCV_CFLAGS -march=rv32imf_zicsr -mabi=ilp32f -O2 -g -ffp-contract=off -fno-math-errno
    -ffunction-sections -fdata-sections -Wall -Wextra -nostdlib -nostartfiles)
set(PF8_CONSOLE_SDK "${PROJECT_SOURCE_DIR}/sdk/console")

function(pf8_riscv_program name)
    cmake_parse_arguments(ARG "" "" "SOURCES;INCLUDES;LDFLAGS" ${ARGN})
    set(elf "${CMAKE_CURRENT_BINARY_DIR}/${name}.elf")
    set(bin "${CMAKE_CURRENT_BINARY_DIR}/${name}.bin")
    set(incs "-I${PF8_CONSOLE_SDK}")
    foreach(inc ${ARG_INCLUDES})
        list(APPEND incs "-I${inc}")
    endforeach()
    set(sdk_files "${PF8_CONSOLE_SDK}/crt0.S" "${PF8_CONSOLE_SDK}/mem.c")
    add_custom_command(
        OUTPUT "${elf}" "${bin}"
        COMMAND "${PF8_RISCV_PREFIX}gcc" ${PF8_RISCV_CFLAGS} ${incs}
                -T "${PF8_CONSOLE_SDK}/link.ld" ${sdk_files} ${ARG_SOURCES}
                -lgcc -Wl,--gc-sections -Wl,--no-warn-rwx-segments ${ARG_LDFLAGS} -o "${elf}"
        COMMAND "${PF8_RISCV_PREFIX}objcopy" -O binary "${elf}" "${bin}"
        DEPENDS ${ARG_SOURCES} ${sdk_files} "${PF8_CONSOLE_SDK}/link.ld"
                "${PF8_CONSOLE_SDK}/pf8_console.h"
        COMMENT "RISC-V: ${name}")
    add_custom_target(${name} ALL DEPENDS "${bin}")
    set(${name}_BIN "${bin}" PARENT_SCOPE)
    set(${name}_ELF "${elf}" PARENT_SCOPE)
endfunction()
