set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)

set(TOOLCHAIN_PREFIX x86_64-w64-mingw32)

set(CMAKE_FIND_ROOT_PATH "/usr/${TOOLCHAIN_PREFIX}")
if (EXISTS "/usr/${TOOLCHAIN_PREFIX}/sys-root/mingw")
    list(APPEND CMAKE_FIND_ROOT_PATH "/usr/${TOOLCHAIN_PREFIX}/sys-root/mingw")
endif ()

# Search host programs (compilers, windres, msgfmt, wine) on the host, and target libraries/headers only in the sysroot.
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

# Prefer the POSIX-threads variant when packaged separately (Debian/Ubuntu) so C++23 std::jthread/std::mutex work.
find_program(MINGW_C_COMPILER   NAMES ${TOOLCHAIN_PREFIX}-gcc-posix ${TOOLCHAIN_PREFIX}-gcc)
find_program(MINGW_CXX_COMPILER NAMES ${TOOLCHAIN_PREFIX}-g++-posix ${TOOLCHAIN_PREFIX}-g++)
find_program(MINGW_RC_COMPILER  NAMES ${TOOLCHAIN_PREFIX}-windres)

if (NOT MINGW_C_COMPILER OR NOT MINGW_CXX_COMPILER OR NOT MINGW_RC_COMPILER)
    message(FATAL_ERROR
        "MinGW-w64 toolchain (${TOOLCHAIN_PREFIX}-gcc/g++/windres) was not found. "
        "Install mingw-w64-gcc (Arch), mingw64-gcc-c++ and mingw64-winpthreads-static (Fedora), "
        "or g++-mingw-w64-x86-64-posix (Debian/Ubuntu).")
endif ()

set(CMAKE_C_COMPILER  "${MINGW_C_COMPILER}")
set(CMAKE_CXX_COMPILER "${MINGW_CXX_COMPILER}")
set(CMAKE_RC_COMPILER "${MINGW_RC_COMPILER}")

find_program(WINE_EXECUTABLE NAMES wine wine64)
if (WINE_EXECUTABLE)
    set(CMAKE_CROSSCOMPILING_EMULATOR "${WINE_EXECUTABLE}")
endif ()
