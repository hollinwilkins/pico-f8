# pf8_add_game(<name> SOURCES <c files> ASSETS <folder>)
#
# Builds a game for the desktop runtime. <folder> holds sprites.png,
# map.txt and flags.txt, which tools/pf8asset turns into C data; it also
# renders <name>_map.png in the build folder for review.
#
# If the RISC-V compiler is present (cmake/RiscV.cmake), it also builds the
# game for the console: <name>_console.elf and .bin in the same folder,
# with the SDK and its console runtime (sdk/console/runtime.c).
function(pf8_add_game name)
    cmake_parse_arguments(ARG "" "ASSETS" "SOURCES" ${ARGN})
    set(dir "${ARG_ASSETS}")
    set(out "${CMAKE_CURRENT_BINARY_DIR}/${name}_assets.c")
    add_custom_command(
        OUTPUT "${out}" "${CMAKE_CURRENT_BINARY_DIR}/${name}_map.png"
        COMMAND pf8asset cart "${dir}/sprites.png" "${dir}/map.txt" "${dir}/flags.txt"
                "${out}" "${CMAKE_CURRENT_BINARY_DIR}/${name}_map.png"
        DEPENDS pf8asset "${dir}/sprites.png" "${dir}/map.txt" "${dir}/flags.txt"
        COMMENT "Converting ${name} assets")
    add_executable(${name} ${ARG_SOURCES} "${out}")
    target_link_libraries(${name} PRIVATE pf8_desktop)
    target_include_directories(${name} PRIVATE "${PROJECT_SOURCE_DIR}/sdk/src")

    if (PF8_RISCV_OK)
        set(sources "")
        foreach(src ${ARG_SOURCES})
            get_filename_component(abs "${src}" ABSOLUTE)
            list(APPEND sources "${abs}")
        endforeach()
        pf8_riscv_program(${name}_console
            SOURCES ${sources} "${out}"
                    "${PROJECT_SOURCE_DIR}/sdk/src/pf8.c" "${PROJECT_SOURCE_DIR}/sdk/src/pf8g.c"
                    "${PF8_FONT_C}" "${PF8_CONSOLE_SDK}/runtime.c"
            INCLUDES "${PROJECT_SOURCE_DIR}/sdk/include" "${PROJECT_SOURCE_DIR}/sdk/src")
        add_dependencies(${name}_console pf8_sdk)   # pf8_font.c is generated in sdk/
    endif()
endfunction()
