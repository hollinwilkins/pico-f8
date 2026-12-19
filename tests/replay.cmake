# Replay test: run a game on a recorded input log and check every frame
# against the stored hashes. Run with cmake -P and these variables:
#   GAME LOG HASHES FRAMETOOL OUT
execute_process(
    COMMAND "${GAME}" --headless --replay "${LOG}" --record-frames "${OUT}.frames"
    RESULT_VARIABLE run_result)
if (NOT run_result EQUAL 0)
    message(FATAL_ERROR "the game failed (${run_result})")
endif()
execute_process(
    COMMAND "${FRAMETOOL}" check "${OUT}.frames" "${HASHES}" "${OUT}-first-bad-frame.png"
    RESULT_VARIABLE check_result)
if (NOT check_result EQUAL 0)
    message(FATAL_ERROR "frames differ from ${HASHES}. If the change is intended, "
                        "run scripts/update-replay.sh to record new hashes.")
endif()
