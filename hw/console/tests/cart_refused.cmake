# Flip one byte of a cart (byte 200, in its code) and check that the bench
# refuses it with "bad checksum" and exit code 3, without running it.
# (CMake cannot write binary files, so Python makes the copy.)
# -DTB=console_tb -DCART=good.pf8 -DOUT=bad.pf8
execute_process(
    COMMAND python3 -c "import sys; b = bytearray(open(sys.argv[1], 'rb').read()); b[200] ^= 0xFF; open(sys.argv[2], 'wb').write(b)"
            "${CART}" "${OUT}"
    RESULT_VARIABLE r)
if (NOT r EQUAL 0)
    message(FATAL_ERROR "could not write ${OUT}")
endif()
execute_process(COMMAND "${TB}" "${OUT}" RESULT_VARIABLE r OUTPUT_VARIABLE out ERROR_VARIABLE out)
message("${out}")
if (NOT r EQUAL 3 OR NOT out MATCHES "cart refused: bad checksum")
    message(FATAL_ERROR "the bench did not refuse the bad cart (exit ${r})")
endif()
