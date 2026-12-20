# The programs on the KV260's ARM side (milestones 4 and 5) that drive the
# board design: pf8-video (switch the screen, look at the registers, send
# words by hand), pf8-play (play a recorded GPU trace) and pf8-run (the
# console daemon: load a cart and play it). Built by hw/board/build.sh ps
# with the aarch64-linux.cmake toolchain. docs/video-hardware.md and
# docs/console-on-board.md explain them.
cmake_minimum_required(VERSION 3.20)
project(pf8_ps C)

set(CMAKE_C_STANDARD 11)
add_compile_options(-Wall -Wextra -O2)
add_link_options(-static)

add_library(pf8board STATIC pf8_board.c)
target_include_directories(pf8board PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}"
                                            "${CMAKE_CURRENT_SOURCE_DIR}/../sdk/include")

add_executable(pf8-video pf8_video.c)
target_link_libraries(pf8-video pf8board)
add_executable(pf8-play pf8_play.c)
target_link_libraries(pf8-play pf8board)
add_executable(pf8-run pf8_run.c ../sdk/src/pf8cart.c)
target_link_libraries(pf8-run pf8board)
