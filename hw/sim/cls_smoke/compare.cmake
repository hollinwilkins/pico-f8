# Run the simulated design and the reference model, then compare frames.
execute_process(COMMAND "${TB}" ${COLOUR} "${OUT}.sim.frames" RESULT_VARIABLE r)
if (NOT r EQUAL 0)
    message(FATAL_ERROR "simulation failed")
endif()
execute_process(COMMAND "${REF}" ${COLOUR} "${OUT}.ref.frames" RESULT_VARIABLE r)
if (NOT r EQUAL 0)
    message(FATAL_ERROR "reference model failed")
endif()
execute_process(COMMAND "${FRAMETOOL}" compare "${OUT}.ref.frames" "${OUT}.sim.frames" "${OUT}-diff.png"
    RESULT_VARIABLE r)
if (NOT r EQUAL 0)
    message(FATAL_ERROR "simulated frame differs from the reference model")
endif()
