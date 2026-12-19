# pf8_add_game(<name> SOURCES <c files> ASSETS <folder>)
#
# Builds a game for the desktop runtime. <folder> holds sprites.png,
# map.txt and flags.txt, which tools/pf8asset turns into C data; it also
# renders <name>_map.png in the build folder for review.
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
endfunction()
