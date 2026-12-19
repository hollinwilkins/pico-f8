# Download the prebuilt wgpu-native library (WebGPU in C) for this platform.
# Same approach as scriblz (cmake/WgpuNative.cmake).

set(PF8_WGPU_NATIVE_VERSION "v29.0.1.1" CACHE STRING
    "wgpu-native version from https://github.com/gfx-rs/wgpu-native/releases")

if (APPLE)
    if (CMAKE_SYSTEM_PROCESSOR MATCHES "arm64|aarch64")
        set(_wgpu_platform "macos-aarch64")
    else()
        set(_wgpu_platform "macos-x86_64")
    endif()
elseif (UNIX)
    if (CMAKE_SYSTEM_PROCESSOR MATCHES "arm64|aarch64")
        set(_wgpu_platform "linux-aarch64")
    else()
        set(_wgpu_platform "linux-x86_64")
    endif()
else()
    message(FATAL_ERROR "[wgpu-native] unsupported platform ${CMAKE_SYSTEM_NAME}")
endif()

if (CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(_wgpu_type "debug")
else()
    set(_wgpu_type "release")
endif()

include(FetchContent)
FetchContent_Declare(
    wgpu_native
    URL "https://github.com/gfx-rs/wgpu-native/releases/download/${PF8_WGPU_NATIVE_VERSION}/wgpu-${_wgpu_platform}-${_wgpu_type}.zip"
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(wgpu_native)

add_library(wgpu_native STATIC IMPORTED GLOBAL)
set_target_properties(wgpu_native PROPERTIES
    IMPORTED_LOCATION "${wgpu_native_SOURCE_DIR}/lib/libwgpu_native.a")
target_include_directories(wgpu_native SYSTEM INTERFACE "${wgpu_native_SOURCE_DIR}/include")
target_compile_definitions(wgpu_native INTERFACE HWGUTIL_WEBGPU_BACKEND_WGPU)

if (APPLE)
    set_property(TARGET wgpu_native APPEND PROPERTY INTERFACE_LINK_LIBRARIES
        "-framework QuartzCore" "-framework CoreFoundation" "-framework Metal"
        "-framework IOKit" "-framework IOSurface")
else()
    set_property(TARGET wgpu_native APPEND PROPERTY INTERFACE_LINK_LIBRARIES dl m pthread)
endif()
