# Test programs for the console, run on console_tb (docs/planning/milestone3.md,
# section 4.9).
set(sw "${CMAKE_CURRENT_SOURCE_DIR}/sw")

# console_ram: its stack moves down to 0x1F000 so the top of RAM is free to test.
pf8_riscv_program(console_ram_sw SOURCES "${sw}/ram.c" LDFLAGS -Wl,--defsym=_stack_top=0x1F000)
add_test(NAME console_ram COMMAND "${console_tb_EXE}" "${console_ram_sw_BIN}")

pf8_riscv_program(console_fpu_sw SOURCES "${sw}/fpu.c")
add_test(NAME console_fpu COMMAND "${console_tb_EXE}" "${console_fpu_sw_BIN}")

pf8_riscv_program(console_regs_sw SOURCES "${sw}/regs.c")
add_test(NAME console_regs COMMAND "${console_tb_EXE}" "${console_regs_sw_BIN}" -s 0x1234abcd -b 11)

set_tests_properties(console_ram console_fpu console_regs PROPERTIES LABELS console)

pf8_riscv_program(console_trap_sw SOURCES "${sw}/trap.c")
add_test(NAME console_trap COMMAND "${console_tb_EXE}" "${console_trap_sw_BIN}" -b 3 -x 0xE0000002)
set_tests_properties(console_trap PROPERTIES LABELS console)

# P2: the GPU and frame timing. The bench checks every GPU word against the
# reference model as it goes.
set(sdk_inc "${PROJECT_SOURCE_DIR}/sdk/include")
pf8_riscv_program(console_gpu_flood_sw SOURCES "${sw}/gpu_flood.c" INCLUDES "${sdk_inc}")
add_test(NAME console_gpu_flood COMMAND "${console_tb_EXE}" "${console_gpu_flood_sw_BIN}"
    -o "${CMAKE_CURRENT_BINARY_DIR}/fail_gpu_flood")

pf8_riscv_program(console_gpu_read_sw SOURCES "${sw}/gpu_read.c" INCLUDES "${sdk_inc}")
add_test(NAME console_gpu_read COMMAND "${console_tb_EXE}" "${console_gpu_read_sw_BIN}")

# frame.c: the seed picks the mode (0 fast, otherwise the timed period).
pf8_riscv_program(console_frame_sw SOURCES "${sw}/frame.c" INCLUDES "${sdk_inc}")
add_test(NAME console_frame_fast COMMAND "${console_tb_EXE}" "${console_frame_sw_BIN}"
    -i "${CMAKE_CURRENT_SOURCE_DIR}/buttons.log" -s 0)
add_test(NAME console_frame_timed COMMAND "${console_tb_EXE}" "${console_frame_sw_BIN}"
    -i "${CMAKE_CURRENT_SOURCE_DIR}/buttons.log" -s 5000 --timed 5000)

set_tests_properties(console_gpu_flood console_gpu_read console_frame_fast console_frame_timed
    PROPERTIES LABELS console)

# P3: the game, built for the console by pf8_add_game (game/CMakeLists.txt).
set(game_bin "${PROJECT_BINARY_DIR}/game/hedgehog_console.bin")
function(console_game_test name frames)
    add_test(NAME ${name}
        COMMAND "${CMAKE_COMMAND}"
            -DTB=${console_tb_EXE}
            -DPROGRAM=${game_bin}
            -DLOG=${PROJECT_SOURCE_DIR}/tests/replays/hedgehog.log
            -DFRAMES=${frames}
            -DFRAMETOOL=$<TARGET_FILE:pf8frame>
            -DHASHES=${PROJECT_SOURCE_DIR}/tests/replays/hedgehog.hashes
            -DOUT=${CMAKE_CURRENT_BINARY_DIR}/${name}
            -P "${CMAKE_CURRENT_SOURCE_DIR}/game.cmake")
endfunction()
console_game_test(console_game 120)
set_tests_properties(console_game PROPERTIES LABELS console)
