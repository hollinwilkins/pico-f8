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

# The .pf8 cart library: round trip and every refusal.
add_executable(test_cart test_cart.c)
target_link_libraries(test_cart PRIVATE pf8_cart)
add_test(NAME cart_library COMMAND test_cart)

# The cart tool on the game's carts: the desktop's has no code, so the
# console's loader would refuse it.
add_test(NAME cart_info_desktop COMMAND pf8cart info "${PROJECT_BINARY_DIR}/game/hedgehog.pf8")
add_test(NAME cart_info_desktop_not_loadable
    COMMAND pf8cart info "${PROJECT_BINARY_DIR}/game/hedgehog.pf8" --console)
set_tests_properties(cart_info_desktop_not_loadable PROPERTIES PASS_REGULAR_EXPRESSION "refused: no code section")
