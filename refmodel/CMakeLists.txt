add_library(pf8_refmodel STATIC pf8ref.c)
target_include_directories(pf8_refmodel PUBLIC .)
target_link_libraries(pf8_refmodel PUBLIC pf8_cmd)
