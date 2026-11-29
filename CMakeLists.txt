cmake_minimum_required(VERSION 4.1)

project(LitRealm LANGUAGES C CXX)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON) # needed for miniz.c on linux

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)


###########################################
### OS specific options and workarounds ###
###########################################
set(WX_LIB_FAKE_TARGET wxWidgets_src_fake_target)

if (WIN32 AND MSVC)
    #    Build wxWidgets using Visual Studio Build Tools 2026
    #
    # 1. Download and install Visual Studio Build Tools 2026: https://aka.ms/vs/stable/vs_BuildTools.exe
    # 2. Download wxWidgets 3.2.9: https://github.com/wxWidgets/wxWidgets/releases/download/v3.2.9/wxWidgets-3.2.9.7z
    # 3. Unpack wxWidgets-3.2.9.7z to ${CMAKE_SOURCE_DIR}/../wxWidgets-3.2.9
    # 4. Run Visual Studio 2026 Developer Command Prompt:
    #    cmd.exe /k "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64
    # 5. Change current directory: cd <path_to>\wxWidgets-3.2.9\build\msw
    # 6. Build debug libs: nmake -f makefile.vc BUILD=debug SHARED=0 RUNTIME_LIBS=static TARGET_CPU=AMD64
    # 7. Build release libs: nmake -f makefile.vc BUILD=release SHARED=0 RUNTIME_LIBS=static TARGET_CPU=AMD64
    set(WX_LIB_PATH "${CMAKE_SOURCE_DIR}/../wxWidgets-3.2.9")
    list(APPEND CMAKE_PREFIX_PATH ${WX_LIB_PATH})

    # Add fake wxWidgets target for code navigation in IDE
    if (EXISTS "${WX_LIB_PATH}")
        file(GLOB_RECURSE WX_LIB_SOURCES
             ${WX_LIB_PATH}/src/common/*.[ch]*
             ${WX_LIB_PATH}/src/generic/*.[ch]*
             ${WX_LIB_PATH}/src/msw/*.[ch]*
        )
        add_library(${WX_LIB_FAKE_TARGET} OBJECT EXCLUDE_FROM_ALL ${WX_LIB_SOURCES})
        target_include_directories(${WX_LIB_FAKE_TARGET} SYSTEM PRIVATE ${WX_LIB_PATH}/lib/vc_x64_lib/mswu ${WX_LIB_PATH}/include)
        target_compile_definitions(${WX_LIB_FAKE_TARGET} PRIVATE __WXMSW__ _FILE_OFFSET_BITS=64)
        message(STATUS "Fake target \"${WX_LIB_FAKE_TARGET}\" has been added for code navigation in IDE.")
    else ()
        message(STATUS "wxWidgets sources has not been found.")
    endif ()

    # "/permissive-": disable Microsoft C++ extensions and compiler non standard behavior
    # "/Zc:preprocessor": disable old non-standard Microsoft preprocessor
    add_compile_options(/permissive- /Zc:preprocessor)

    # Select static MSVC runtime (should be consistent with MSVC runtime in wxWidgets)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

    # Add global includes for MSVC CRT sources (for code navigation in IDE)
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
        message(STATUS "MSVC CRT has not been found. MSVC CRT sources will be unavailable.")
    endif ()

    # Create .lldbinit to enable UTF-8 in LLDB for CLion on Windows
    if (DEFINED ENV{CLION_IDE})
        set(LLDBINIT_PATH "$ENV{USERPROFILE}/.lldbinit")
        file(TO_CMAKE_PATH "${LLDBINIT_PATH}" LLDBINIT_PATH)

        set(LLDBINIT_LINE "target stop-hook add -o \"jb_renderers_override_charset utf8\"")

        if (EXISTS "${LLDBINIT_PATH}")
            file(READ "${LLDBINIT_PATH}" LLDBINIT_CONTENT)
        else ()
            set(LLDBINIT_CONTENT "")
        endif ()

        if (NOT LLDBINIT_CONTENT MATCHES "jb_renderers_override_charset")
            file(APPEND "${LLDBINIT_PATH}" "${LLDBINIT_LINE}\n")
            message(STATUS "Enable UTF-8 in LLDB for CLion on Windows, ${LLDBINIT_PATH} has been updated.")
        endif ()
    endif ()
elseif (LINUX)
    # These steps are necessary only for wxWidgets sources navigation in IDE.
    #
    # 1. Download wxWidgets 3.2.9: https://github.com/wxWidgets/wxWidgets/releases/download/v3.2.9/wxWidgets-3.2.9.7z
    # 2. Unpack wxWidgets-3.2.9.7z to ${CMAKE_SOURCE_DIR}/../wxWidgets-3.2.9
    set(WX_LIB_PATH "${CMAKE_SOURCE_DIR}/../wxWidgets-3.2.9")

    # Add fake wxWidgets target for code navigation in IDE
    if (EXISTS "${WX_LIB_PATH}")
        file(GLOB_RECURSE WX_LIB_SOURCES
             ${WX_LIB_PATH}/src/common/*.[ch]*
             ${WX_LIB_PATH}/src/generic/*.[ch]*
             ${WX_LIB_PATH}/src/gtk/*.[ch]*
        )
        add_library(${WX_LIB_FAKE_TARGET} OBJECT EXCLUDE_FROM_ALL ${WX_LIB_SOURCES})
        target_include_directories(${WX_LIB_FAKE_TARGET} SYSTEM PRIVATE /usr/lib/wx/include/gtk3-unicode-3.2 /usr/include/wx-3.2)
        target_compile_definitions(${WX_LIB_FAKE_TARGET} PRIVATE WXUSINGDLL __WXGTK3__ __WXGTK__ _FILE_OFFSET_BITS=64)
        message(STATUS "Fake target \"${WX_LIB_FAKE_TARGET}\" has been added for code navigation in IDE.")
    else ()
        message(STATUS "wxWidgets sources has not been found.")
    endif ()
else ()
    message(FATAL_ERROR "Unsupported OS or compiler!")
endif ()


###########################
### Find wxWidgets libs ###
###########################
find_package(wxWidgets REQUIRED COMPONENTS core base html)


####################
### Source files ###
####################
file(GLOB SRC_FILES RELATIVE ${CMAKE_SOURCE_DIR} src/*.[ch]*)
file(GLOB_RECURSE SRC_FILES_RGLOB RELATIVE ${CMAKE_SOURCE_DIR}
     src/inpx/*.[ch]*
     src/lib/*.[ch]*
     src/ui/*.[ch]*
)

list(APPEND SRC_FILES ${SRC_FILES_RGLOB})

if (WIN32)
    list(APPEND SRC_FILES winspec/manifest.rc)
endif ()

# Remove utf8proc data file from direct build
list(REMOVE_ITEM SRC_FILES src/lib/utf8proc/utf8proc_data.c)

####################
### Build target ###
####################
set(TARGET_NAME LitRealm)
add_executable(${TARGET_NAME} ${SRC_FILES})


######################
### Common options ###
######################
target_include_directories(${TARGET_NAME} PRIVATE src)
target_compile_definitions(${TARGET_NAME} PRIVATE MZIP_USE_PCH=1 UTF8PROC_STATIC)
target_link_libraries(${TARGET_NAME} PRIVATE wxWidgets::wxWidgets)
target_precompile_headers(${TARGET_NAME} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${CMAKE_SOURCE_DIR}/src/pch.hpp>)


###########################
### OS specific options ###
###########################
if (MSVC)
    # Windows specific options
    set_property(TARGET ${TARGET_NAME} PROPERTY WIN32_EXECUTABLE ON)
    target_compile_definitions(${TARGET_NAME} PRIVATE _CRT_SECURE_NO_WARNINGS)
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


######################################
### Copy assets to build directory ###
######################################
add_custom_command(TARGET ${TARGET_NAME} POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_directory
                   "${CMAKE_SOURCE_DIR}/assets"
                   "$<TARGET_FILE_DIR:${TARGET_NAME}>/assets"
                   COMMENT "Copy assets to build directory"
)

find_program(MSGFMT_EXECUTABLE msgfmt)

if (MSGFMT_EXECUTABLE)
    # A stamp file carries the dependency on the catalogs: a POST_BUILD step alone would only run
    # when the executable is relinked, so an edited .po would leave a stale .mo behind.
    file(GLOB PO_FILES "${CMAKE_SOURCE_DIR}/assets/i18n/*/LC_MESSAGES/*.po")

    set(TRANSLATIONS_STAMP "${CMAKE_CURRENT_BINARY_DIR}/translations.stamp")

    add_custom_command(OUTPUT "${TRANSLATIONS_STAMP}"
                       COMMAND ${CMAKE_COMMAND}
                               -DASSETS_SRC=${CMAKE_SOURCE_DIR}/assets
                               -DASSETS_DST=$<TARGET_FILE_DIR:${TARGET_NAME}>/assets
                               -DMSGFMT=${MSGFMT_EXECUTABLE}
                               -P ${CMAKE_SOURCE_DIR}/cmake/BuildTranslations.cmake
                       COMMAND ${CMAKE_COMMAND} -E touch "${TRANSLATIONS_STAMP}"
                       DEPENDS ${PO_FILES} ${CMAKE_SOURCE_DIR}/cmake/BuildTranslations.cmake
                       COMMENT "Compile UI translations"
                       VERBATIM)

    add_custom_target(translations ALL DEPENDS "${TRANSLATIONS_STAMP}")
    add_dependencies(${TARGET_NAME} translations)
else ()
    message(STATUS "msgfmt has not been found. UI translations will not be compiled.")
endif ()


##############################
### Tests (litrealm_tests) ###
##############################
enable_testing()

file(GLOB TEST_SRC_FILES RELATIVE ${CMAKE_SOURCE_DIR} tests/*.cpp)

add_executable(litrealm_tests
    ${TEST_SRC_FILES}
    src/books_common.cpp
    src/books_cover.cpp
    src/books_export.cpp
    src/ui/I18n.cpp
    src/ui/BookSort.cpp
    src/ui/Format.cpp
    src/ui/SearchService.cpp
    src/ui/CoverService.cpp
    src/lib/miniz/miniz.c
    src/lib/roaring/roaring.c
    src/lib/utf8proc/utf8proc.c
)

target_include_directories(litrealm_tests PRIVATE src tests)
target_compile_definitions(litrealm_tests PRIVATE MZIP_USE_PCH=1 UTF8PROC_STATIC)
target_link_libraries(litrealm_tests PRIVATE wxWidgets::wxWidgets)
target_precompile_headers(litrealm_tests PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${CMAKE_SOURCE_DIR}/src/pch.hpp>)

if (MSVC)
    target_compile_definitions(litrealm_tests PRIVATE _CRT_SECURE_NO_WARNINGS)
else ()
    target_link_libraries(litrealm_tests PRIVATE stdc++exp) # for std::stacktrace on GCC
endif ()

add_test(NAME litrealm_tests COMMAND litrealm_tests)
set_tests_properties(litrealm_tests PROPERTIES TIMEOUT 1800)
