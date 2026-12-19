add_executable(test_refmodel test_refmodel.c)
target_link_libraries(test_refmodel PRIVATE pf8_refmodel)
add_test(NAME refmodel COMMAND test_refmodel)

add_executable(test_sdk test_sdk.c)
target_link_libraries(test_sdk PRIVATE pf8_sdk)
target_include_directories(test_sdk PRIVATE "${PROJECT_SOURCE_DIR}/sdk/src")
add_test(NAME sdk COMMAND test_sdk)

# The recorded play-through of the game must give the same frames every time.
add_test(NAME replay_hedgehog
    COMMAND "${CMAKE_COMMAND}"
        -DGAME=$<TARGET_FILE:hedgehog>
        -DFRAMETOOL=$<TARGET_FILE:pf8frame>
        -DLOG=${CMAKE_CURRENT_SOURCE_DIR}/replays/hedgehog.log
        -DHASHES=${CMAKE_CURRENT_SOURCE_DIR}/replays/hedgehog.hashes
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/replay_hedgehog
        -P "${CMAKE_CURRENT_SOURCE_DIR}/replay.cmake")
