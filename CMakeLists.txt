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
elseif (NOT LINUX)
    message(FATAL_ERROR "Unsupported OS or compiler!")
endif ()


###########################
### Find wxWidgets libs ###
###########################
if (LINUX)
    set(wx_source_dir "${CMAKE_CURRENT_SOURCE_DIR}/src/lib/wxWidgets")
    set(wx_init_hint "Run 'git submodule update --init --recursive' from the LitRealm checkout.")
    if (NOT EXISTS "${wx_source_dir}/CMakeLists.txt" OR NOT EXISTS "${wx_source_dir}/.gitmodules")
        message(FATAL_ERROR "The wxWidgets submodule is missing. ${wx_init_hint}")
    endif ()

    function(check_wx_submodules directory)
        if (NOT EXISTS "${directory}/.gitmodules")
            return()
        endif ()
        file(STRINGS "${directory}/.gitmodules" submodule_paths REGEX "^[ \t]*path[ \t]*=")
        foreach (submodule_path IN LISTS submodule_paths)
            string(REGEX REPLACE "^[ \t]*path[ \t]*=[ \t]*" "" submodule_path "${submodule_path}")
            set(submodule_dir "${directory}/${submodule_path}")
            file(GLOB submodule_files "${submodule_dir}/*")
            list(FILTER submodule_files EXCLUDE REGEX "/[.]git$")
            if (NOT submodule_files)
                file(RELATIVE_PATH missing_path "${wx_source_dir}" "${submodule_dir}")
                message(FATAL_ERROR "The wxWidgets submodule '${missing_path}' is missing. ${wx_init_hint}")
            endif ()
            check_wx_submodules("${submodule_dir}")
        endforeach ()
    endfunction()
    check_wx_submodules("${wx_source_dir}")

    set(wxBUILD_TOOLKIT gtk3 CACHE STRING "wxWidgets toolkit" FORCE)
    set(wxBUILD_SHARED OFF CACHE BOOL "Build wxWidgets as shared libraries" FORCE)
    add_subdirectory("${wx_source_dir}" "${CMAKE_CURRENT_BINARY_DIR}/wxWidgets" EXCLUDE_FROM_ALL)
    set(litrealm_wx_libraries wx::core wx::base wx::html)
else ()
    find_package(wxWidgets REQUIRED COMPONENTS core base html)
    set(litrealm_wx_libraries wxWidgets::wxWidgets)
endif ()


####################
### Source files ###
####################
file(GLOB SRC_FILES RELATIVE ${CMAKE_SOURCE_DIR} src/*.[ch]*)
file(GLOB_RECURSE SRC_FILES_RGLOB RELATIVE ${CMAKE_SOURCE_DIR}
     src/inpx/*.[ch]*
     src/ui/*.[ch]*
)

set(LITREALM_VENDOR_SOURCES
    src/lib/miniz/miniz.c
    src/lib/pugixml/pugixml.cpp
    src/lib/roaring/roaring.c
    src/lib/utf8proc/utf8proc.c
)
set(LITREALM_CONVERT_SOURCES
    src/convert/epub_writer.cpp
    src/convert/fb2_parser.cpp
    src/convert/text_writer.cpp
    src/convert/zip_writer.cpp
)
set_source_files_properties(src/lib/pugixml/pugixml.cpp ${LITREALM_CONVERT_SOURCES} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
list(APPEND SRC_FILES ${SRC_FILES_RGLOB} ${LITREALM_CONVERT_SOURCES} ${LITREALM_VENDOR_SOURCES})

if (WIN32)
    list(APPEND SRC_FILES winspec/manifest.rc)
endif ()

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
target_link_libraries(${TARGET_NAME} PRIVATE ${litrealm_wx_libraries})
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

    include(GNUInstallDirs)
    install(TARGETS ${TARGET_NAME} RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
    install(DIRECTORY "${CMAKE_SOURCE_DIR}/assets" DESTINATION "${CMAKE_INSTALL_BINDIR}")
    install(FILES "${CMAKE_SOURCE_DIR}/assets/LitRealm.desktop"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/applications"
            COMPONENT desktop)
    foreach (icon_size 16 32 48 64 128 256)
        install(FILES "${CMAKE_SOURCE_DIR}/assets/LitRealm_${icon_size}x${icon_size}.png"
                DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/${icon_size}x${icon_size}/apps"
                RENAME "LitRealm.png"
                COMPONENT desktop)
    endforeach ()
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
    src/inpx/index_cache.cpp
    src/ui/I18n.cpp
    src/ui/BookSort.cpp
    src/ui/Format.cpp
    src/ui/SearchService.cpp
    src/ui/CoverService.cpp
    src/ui/ExportService.cpp
    ${LITREALM_CONVERT_SOURCES}
    ${LITREALM_VENDOR_SOURCES}
)

target_include_directories(litrealm_tests PRIVATE src tests)
target_compile_definitions(litrealm_tests PRIVATE MZIP_USE_PCH=1 UTF8PROC_STATIC)
target_link_libraries(litrealm_tests PRIVATE ${litrealm_wx_libraries})
target_precompile_headers(litrealm_tests PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${CMAKE_SOURCE_DIR}/src/pch.hpp>)

if (MSVC)
    target_compile_definitions(litrealm_tests PRIVATE _CRT_SECURE_NO_WARNINGS)
else ()
    target_link_libraries(litrealm_tests PRIVATE stdc++exp) # for std::stacktrace on GCC
endif ()

add_test(NAME litrealm_tests COMMAND litrealm_tests)
set_tests_properties(litrealm_tests PROPERTIES TIMEOUT 1800)
