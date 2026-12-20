# pf8_add_game(<name> SOURCES <c files> ASSETS <folder>)
#
# Builds a game. <folder> holds sprites.png, map.txt and flags.txt, which
# tools/pf8asset turns into the raw sprite sheet, map and flags; it also
# renders <name>_map.png in the build folder for review. Then, in the build
# folder:
#
#   <name>, <name>.pf8         the desktop program, and its cart: the assets
#                              only, read by the program at start-up
#   <name>_console.pf8         if the RISC-V compiler is present
#                              (cmake/RiscV.cmake): the game for the console,
#                              its code and assets in one cart
#   <name>_console.elf, .bin   the console build's program on its own
function(pf8_add_game name)
    cmake_parse_arguments(ARG "" "ASSETS" "SOURCES" ${ARGN})
    set(dir "${ARG_ASSETS}")
    set(bin "${CMAKE_CURRENT_BINARY_DIR}")
    set(raw "${bin}/${name}.gfx" "${bin}/${name}.map" "${bin}/${name}.flags")
    add_custom_command(
        OUTPUT ${raw} "${bin}/${name}_map.png"
        COMMAND pf8asset assets "${dir}/sprites.png" "${dir}/map.txt" "${dir}/flags.txt"
                "${bin}/${name}" "${bin}/${name}_map.png"
        DEPENDS pf8asset "${dir}/sprites.png" "${dir}/map.txt" "${dir}/flags.txt"
        COMMENT "Converting ${name} assets")
    set(asset_args --title "${name}" --gfx "${bin}/${name}.gfx" --map "${bin}/${name}.map"
                   --flags "${bin}/${name}.flags")

    # The desktop program and its assets-only cart, next to it.
    add_custom_command(
        OUTPUT "${bin}/${name}.pf8"
        COMMAND pf8cart build "${bin}/${name}.pf8" ${asset_args}
        DEPENDS pf8cart ${raw}
        COMMENT "Cart: ${name}.pf8")
    add_custom_target(${name}_cart ALL DEPENDS "${bin}/${name}.pf8")
    add_executable(${name} ${ARG_SOURCES})
    target_link_libraries(${name} PRIVATE pf8_desktop)
    target_include_directories(${name} PRIVATE "${PROJECT_SOURCE_DIR}/sdk/src")
    set_target_properties(${name} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${bin}")
    add_dependencies(${name} ${name}_cart)

    if (PF8_RISCV_OK)
        set(sources "")
        foreach(src ${ARG_SOURCES})
            get_filename_component(abs "${src}" ABSOLUTE)
            list(APPEND sources "${abs}")
        endforeach()
        pf8_riscv_program(${name}_console
            SOURCES ${sources}
                    "${PROJECT_SOURCE_DIR}/sdk/src/pf8.c" "${PROJECT_SOURCE_DIR}/sdk/src/pf8g.c"
                    "${PROJECT_SOURCE_DIR}/sdk/src/pf8cart.c"
                    "${PF8_FONT_C}" "${PF8_CONSOLE_SDK}/runtime.c"
            INCLUDES "${PROJECT_SOURCE_DIR}/sdk/include" "${PROJECT_SOURCE_DIR}/sdk/src")
        add_dependencies(${name}_console pf8_sdk)   # pf8_font.c is generated in sdk/
        add_custom_command(
            OUTPUT "${bin}/${name}_console.pf8"
            COMMAND pf8cart build "${bin}/${name}_console.pf8" --elf "${${name}_console_ELF}" ${asset_args}
            COMMAND pf8cart info "${bin}/${name}_console.pf8" --console
            DEPENDS pf8cart ${raw} "${${name}_console_ELF}"
            COMMENT "Cart: ${name}_console.pf8")
        add_custom_target(${name}_console_cart ALL DEPENDS "${bin}/${name}_console.pf8")
        add_dependencies(${name}_console_cart ${name}_console)
    endif()
endfunction()
