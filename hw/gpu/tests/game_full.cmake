# The whole play-through on the GPU (test gpu_game_full). Run with cmake -P
# and these variables: TB TRACE BUDGET FRAMETOOL HASHES OUT
#
# The bench checks every frame against the reference model; then the frames
# the GPU displayed are checked against the hashes M1 stored for the game,
# so the GPU is shown to draw exactly what the game drew in M1.
execute_process(
    COMMAND "${TB}" "${TRACE}" -b "${BUDGET}" -f "${OUT}.frames" -o "${OUT}-fail"
    RESULT_VARIABLE tb_result)
if (NOT tb_result EQUAL 0)
    message(FATAL_ERROR "the GPU and the reference model differ, or a frame is over budget (${tb_result})")
endif()
execute_process(
    COMMAND "${FRAMETOOL}" check "${OUT}.frames" "${HASHES}" "${OUT}-first-bad-frame.png"
    RESULT_VARIABLE check_result)
if (NOT check_result EQUAL 0)
    message(FATAL_ERROR "the GPU's frames differ from ${HASHES}")
endif()
