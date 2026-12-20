add_library(pf8_png STATIC png_util.c)
target_include_directories(pf8_png PUBLIC .)
target_link_libraries(pf8_png PUBLIC libpng PRIVATE pf8_refmodel)

add_executable(pf8asset pf8asset.c)
target_link_libraries(pf8asset PRIVATE pf8_png pf8_cmd)

add_executable(pf8frame pf8frame.c)
target_link_libraries(pf8frame PRIVATE pf8_png)

add_executable(pf8trace pf8trace.c)
target_link_libraries(pf8trace PRIVATE pf8_refmodel)

add_executable(pf8cart pf8cart.c)
target_link_libraries(pf8cart PRIVATE pf8_cart)
