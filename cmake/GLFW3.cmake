# Build GLFW 3.4 from source. Same approach as scriblz (cmake/GLFW3.cmake).

include(FetchContent)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    glfw
    GIT_REPOSITORY https://github.com/glfw/glfw
    GIT_TAG 3.4
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(glfw)

# only build GLFW when something links against it
set_property(DIRECTORY "${glfw_SOURCE_DIR}" PROPERTY EXCLUDE_FROM_ALL TRUE)
