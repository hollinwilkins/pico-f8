# The game on the console (tests console_game and console_game_full). Run
# with cmake -P and these variables: TB PROGRAM LOG FRAMES FRAMETOOL HASHES OUT
#
# The bench runs the game with M1's input log for FRAMES frames, checking
# the GPU against the reference model as it goes; then the frames the
# console showed are checked against the first FRAMES of M1's frame hashes,
# so the console is shown to play exactly as the desktop did in M1.
#
# Every frame must also fit in 1 666 667 cycles, a sixtieth of a second at
# 100 MHz (--budget), and each frame's cycles go to ${OUT}.csv.
# A frame takes at most about 181 000 cycles (milestone3.md, P3), so 400 000
# a frame is plenty; a game that has crashed fails in minutes, not hours.
math(EXPR cycles "${FRAMES} * 400000")
file(STRINGS "${HASHES}" lines LIMIT_COUNT ${FRAMES})
list(JOIN lines "\n" text)
file(WRITE "${OUT}.hashes" "${text}\n")
execute_process(
    COMMAND "${TB}" "${PROGRAM}" -i "${LOG}" -n ${FRAMES} -c ${cycles} -f "${OUT}.frames" -o "${OUT}-fail"
            --budget 1666667 --stats "${OUT}.csv"
    RESULT_VARIABLE tb_result)
if (NOT tb_result EQUAL 0)
    message(FATAL_ERROR "the console run failed (${tb_result})")
endif()
execute_process(
    COMMAND "${FRAMETOOL}" check "${OUT}.frames" "${OUT}.hashes" "${OUT}-first-bad-frame.png"
    RESULT_VARIABLE check_result)
if (NOT check_result EQUAL 0)
    message(FATAL_ERROR "the console's frames differ from ${HASHES}")
endif()
