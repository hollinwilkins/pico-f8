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

# P3/P4: the game's cart, built for the console by pf8_add_game (cmake/Pf8Game.cmake).
set(game_bin "${PROJECT_BINARY_DIR}/game/hedgehog_console.pf8")   # the game's cart (P4)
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
# P5: the whole of M1's play-through, 948 frames, about 146 million cycles
# (about seven minutes). Run with ctest --preset debug-long.
console_game_test(console_game_full 948)
set_tests_properties(console_game_full PROPERTIES LABELS "console;long" TIMEOUT 3600)

# P4: a program that reads its own cart, and a cart the bench must refuse.
set(cart_out "${CMAKE_CURRENT_BINARY_DIR}/cart.pf8")
# The EXTRA section: 7000 numbered lines ("line 00000\n" ...), 77 000 bytes,
# so the cart is bigger than 64 KB and its end needs address bit 16.
set(cart_extra "${CMAKE_CURRENT_BINARY_DIR}/cart_extra.txt")
set(text "")
foreach(i RANGE 6999)
    string(LENGTH "${i}" digits)
    math(EXPR pad "5 - ${digits}")
    string(REPEAT "0" ${pad} zeros)
    string(APPEND text "line ${zeros}${i}\n")
endforeach()
file(WRITE "${cart_extra}.new" "${text}")
file(COPY_FILE "${cart_extra}.new" "${cart_extra}" ONLY_IF_DIFFERENT)
pf8_riscv_program(console_cart_sw SOURCES "${sw}/cart.c" "${PROJECT_SOURCE_DIR}/sdk/src/pf8cart.c"
    INCLUDES "${sdk_inc}")
add_custom_command(
    OUTPUT "${cart_out}"
    COMMAND pf8cart build "${cart_out}" --elf "${console_cart_sw_ELF}" --title "cart test"
            --section 9 "${cart_extra}"
    DEPENDS pf8cart "${console_cart_sw_ELF}" "${cart_extra}"
    COMMENT "Cart: cart.pf8")
add_custom_target(console_cart_pf8 ALL DEPENDS "${cart_out}")
add_dependencies(console_cart_pf8 console_cart_sw)
add_test(NAME console_cart COMMAND "${console_tb_EXE}" "${cart_out}" -b 1 -c 5000000)
# Loading the cart first: a loader that also writes program RAM's words into
# the cart buffer would now spoil the cart.
add_test(NAME console_cart_first COMMAND "${console_tb_EXE}" "${cart_out}" -b 1 -c 5000000 --cart-first)

# The same cart with one byte of its code flipped: the bench, like the
# board's loader, must refuse it before the core runs.
add_test(NAME console_cart_refused
    COMMAND "${CMAKE_COMMAND}" -DTB=${console_tb_EXE} -DCART=${cart_out}
            -DOUT=${CMAKE_CURRENT_BINARY_DIR}/cart_bad.pf8
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cart_refused.cmake")
set_tests_properties(console_cart console_cart_first console_cart_refused PROPERTIES LABELS console)
