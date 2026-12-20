# Test programs for the console, run on console_tb (docs/planning/milestone3.md,
# section 4.9).
set(sw "${CMAKE_CURRENT_SOURCE_DIR}/sw")

# console_ram: its stack moves down to 0x1F000 so the top of RAM is free to test.
pf8_riscv_program(console_ram_sw SOURCES "${sw}/ram.c" LDFLAGS -Wl,--defsym=_stack_top=0x1F000)
add_test(NAME console_ram COMMAND "${console_tb_EXE}" "${console_ram_sw_BIN}")

pf8_riscv_program(console_fpu_sw SOURCES "${sw}/fpu.c")
add_test(NAME console_fpu COMMAND "${console_tb_EXE}" "${console_fpu_sw_BIN}")

pf8_riscv_program(console_regs_sw SOURCES "${sw}/regs.c")
add_test(NAME console_regs COMMAND "${console_tb_EXE}" "${console_regs_sw_BIN}" -s 0x1234abcd -b 8)

set_tests_properties(console_ram console_fpu console_regs PROPERTIES LABELS console)

pf8_riscv_program(console_trap_sw SOURCES "${sw}/trap.c")
add_test(NAME console_trap COMMAND "${console_tb_EXE}" "${console_trap_sw_BIN}" -b 3 -x 0xE0000002)
set_tests_properties(console_trap PROPERTIES LABELS console)
