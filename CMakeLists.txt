cmake_minimum_required(VERSION 4.1)

project(LitRealm LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)


################################################
### Windows specific options and workarounds ###
################################################
if (MSVC)
    #    Build wxWidgets using Visual Studio Build Tools 2026
    #
    # 1. Download and install Visual Studio Build Tools 2026: https://aka.ms/vs/stable/vs_BuildTools.exe
    # 2. Download wxWidgets 3.2.9: https://github.com/wxWidgets/wxWidgets/releases/download/v3.2.9/wxWidgets-3.2.9.7z
    # 3. Unpack wxWidgets-3.2.9.7z to ${CMAKE_SOURCE_DIR}/../wxWidgets-3.2.9
    # 4. Run Visual Studio 2026 Developer Command Prompt:
    #    cmd.exe /k "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64
    # 5. Change current directory: cd ...\wxWidgets-3.2.9\build\msw
    # 6. Build debug libs: nmake -f makefile.vc BUILD=debug SHARED=0 RUNTIME_LIBS=static TARGET_CPU=AMD64
    # 7. Build release libs: nmake -f makefile.vc BUILD=release SHARED=0 RUNTIME_LIBS=static TARGET_CPU=AMD64
    list(APPEND CMAKE_PREFIX_PATH "${CMAKE_SOURCE_DIR}/../wxWidgets-3.2.9")

    # "/permissive-": disable Microsoft C++ extensions and compiler non standard behavior
    # "/Zc:preprocessor": disable old non-standard Microsoft preprocessor
    add_compile_options(/permissive- /Zc:preprocessor)

    # Select static MSVC runtime (should be consistent with MSVC runtime in wxWidgets)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

    # Add global includes for MSVC CRT sources (for debug purposes)
    get_filename_component(COMPILER_DIR "${CMAKE_CXX_COMPILER}" DIRECTORY)
    string(REGEX MATCH ".*/MSVC/[^/]+" MSVC_ROOT "${CMAKE_CXX_COMPILER}")
    set(MSVC_CRT_SRC_DIR "${MSVC_ROOT}/crt/src")

    if (EXISTS "${MSVC_CRT_SRC_DIR}")
        include_directories(
        "${MSVC_CRT_SRC_DIR}"
        "${MSVC_CRT_SRC_DIR}/stl"
        "${MSVC_CRT_SRC_DIR}/vcruntime"
        )
        message(STATUS "MSVC CRT has been added as a global include: ${MSVC_CRT_SRC_DIR}")
    else ()
        message(STATUS "MSVC CRT has not been found. Debug step into MSVC CRT sources will be unavailable.")
    endif ()
endif ()


###########################
### Find wxWidgets libs ###
###########################
find_package(wxWidgets REQUIRED COMPONENTS core base)


####################
### Source files ###
####################
list(APPEND SRC_FILES_MASK
     src/*.[c,h]pp
     src/ui/*.[c,h]pp
     src/ui/assets/*.[c,h]pp
     src/ui/gen/*.[c,h]pp
)
if (MSVC)
    list(APPEND SRC_FILES_MASK winres/manifest.rc)
endif ()

file(GLOB SRC_FILES RELATIVE ${CMAKE_SOURCE_DIR} ${SRC_FILES_MASK})


####################
### Build target ###
####################
set(TARGET_NAME LitRealm)
add_executable(${TARGET_NAME} ${SRC_FILES})


######################
### Common options ###
######################
target_include_directories(${TARGET_NAME} PRIVATE src)
#target_compile_definitions(${TARGET_NAME} PRIVATE )
target_link_libraries(${TARGET_NAME} PRIVATE wxWidgets::wxWidgets)
target_precompile_headers(${TARGET_NAME} PRIVATE src/pch.hpp)


###########################
### OS specific options ###
###########################
if (MSVC)
    # Windows specific options
    set_property(TARGET ${TARGET_NAME} PROPERTY WIN32_EXECUTABLE ON)
    target_link_options(${TARGET_NAME} PRIVATE "/MANIFEST:NO") # We use our own manifest file

else ()
    # Linux specific options
    target_compile_options(${TARGET_NAME} PRIVATE
                           $<$<CONFIG:Release>:-flto=auto>
                           $<$<CONFIG:Release>:-ffunction-sections>
                           $<$<CONFIG:Release>:-fdata-sections>
    )

    target_link_options(${TARGET_NAME} PRIVATE
                        # -static
                        # -static-libgcc
                        # -static-libstdc++
                        $<$<CONFIG:Release>:-flto=auto>
                        $<$<CONFIG:Release>:-Wl,--gc-sections>
                        $<$<CONFIG:Release>:-Wl,--strip-all>
                        $<$<CONFIG:Release>:-s>
    )

    target_link_libraries(${TARGET_NAME} PRIVATE stdc++exp) # for std::stacktrace on GCC
endif ()
