# Cross-compiling for the KV260's ARM side (Ubuntu 24.04, aarch64) from an
# x86-64 machine with Ubuntu's gcc-aarch64-linux-gnu. The programs are
# linked statically, so the board's own C library version does not matter.
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
set(CMAKE_C_COMPILER aarch64-linux-gnu-gcc)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
