# The desktop runtime: owns main(), runs the game against the reference
# model, shows frames in a window and records runs.
add_library(pf8_desktop STATIC runtime.c)
target_include_directories(pf8_desktop PRIVATE "${PROJECT_SOURCE_DIR}/sdk/src")
target_link_libraries(pf8_desktop PUBLIC pf8_sdk pf8_refmodel)

if (PF8_WINDOW)
    target_sources(pf8_desktop PRIVATE window.c)
    target_compile_definitions(pf8_desktop PRIVATE PF8_WINDOW GLFW_INCLUDE_NONE)
    target_include_directories(pf8_desktop PRIVATE "${PROJECT_SOURCE_DIR}/third_party/hw_gutil")
    target_link_libraries(pf8_desktop PUBLIC glfw wgpu_native)
    if (APPLE)
        # hw_gutil.h creates the Metal layer in Objective-C (as in scriblz).
        set_source_files_properties(window.c PROPERTIES LANGUAGE OBJC)
        target_compile_definitions(pf8_desktop PRIVATE GLFW_EXPOSE_NATIVE_COCOA)
    else()
        # Not set in scriblz: without these hw_gutil.h has no Linux surface.
        target_compile_definitions(pf8_desktop PRIVATE GLFW_EXPOSE_NATIVE_X11 GLFW_EXPOSE_NATIVE_WAYLAND)
    endif()
endif()
