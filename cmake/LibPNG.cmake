# Build libpng from source. Same approach as scriblz (cmake/LibPNG.cmake).

include(FetchContent)
set(PNG_TESTS OFF CACHE BOOL "" FORCE)
set(PNG_TOOLS OFF CACHE BOOL "" FORCE)
set(PNG_SHARED OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    libpng
    GIT_REPOSITORY https://github.com/pnggroup/libpng
    GIT_TAG v1.6.58
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(libpng)

set_property(DIRECTORY "${libpng_SOURCE_DIR}" PROPERTY EXCLUDE_FROM_ALL TRUE)
add_library(libpng ALIAS png_static)
