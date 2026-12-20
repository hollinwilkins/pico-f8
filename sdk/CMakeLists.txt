# Default font, generated from the CC-0 font image.
set(font_c "${CMAKE_CURRENT_BINARY_DIR}/pf8_font.c")
set(PF8_FONT_C "${font_c}" PARENT_SCOPE)   # also compiled into console builds of games
add_custom_command(
    OUTPUT "${font_c}"
    COMMAND pf8asset font "${CMAKE_CURRENT_SOURCE_DIR}/assets/pf8_font.png" "${font_c}"
    DEPENDS pf8asset "${CMAKE_CURRENT_SOURCE_DIR}/assets/pf8_font.png"
    COMMENT "Converting the default font")

# The SDK as built for the desktop. The RISC-V build (M3) uses the same files.
# The .pf8 cart library on its own: the cart tool and the console's test
# bench use it without the rest of the SDK.
add_library(pf8_cart STATIC src/pf8cart.c)
target_include_directories(pf8_cart PUBLIC include)

add_library(pf8_sdk STATIC src/pf8.c src/pf8g.c "${font_c}")
target_include_directories(pf8_sdk PUBLIC include PRIVATE src)
target_link_libraries(pf8_sdk PUBLIC pf8_cart)

# Header-only target for code that needs the command encoding.
add_library(pf8_cmd INTERFACE)
target_include_directories(pf8_cmd INTERFACE include)
