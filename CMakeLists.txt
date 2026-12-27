cmake_minimum_required(VERSION 4.1)

project(LitRealm VERSION 1.1.1 LANGUAGES C CXX)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON) # needed for miniz.c

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)


##########################################
### Supported platforms and compilers  ###
##########################################
if (NOT ((LINUX OR (WIN32 AND MINGW))
         AND CMAKE_C_COMPILER_ID STREQUAL "GNU"
         AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU"))
    message(FATAL_ERROR
        "Unsupported platform or compiler (${CMAKE_SYSTEM_NAME} / C=${CMAKE_C_COMPILER_ID}, CXX=${CMAKE_CXX_COMPILER_ID}). "
        "Supported targets: Linux (GCC) and Windows cross-compilation (MinGW-w64 GCC).")
endif ()

# Strip local absolute source and build paths from __FILE__ and debug metadata in Release builds
# (including static wxWidgets libraries built via add_subdirectory below).
# GCC applies the last matching -ffile-prefix-map, so map CMAKE_BINARY_DIR after CMAKE_SOURCE_DIR.
add_compile_options(
    "$<$<AND:$<CONFIG:Release>,$<COMPILE_LANGUAGE:C,CXX>>:-ffile-prefix-map=${CMAKE_SOURCE_DIR}=.>"
    "$<$<AND:$<CONFIG:Release>,$<COMPILE_LANGUAGE:C,CXX>>:-ffile-prefix-map=${CMAKE_BINARY_DIR}=build>"
)


###########################
### Find wxWidgets libs ###
###########################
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

set(wxBUILD_SHARED OFF CACHE BOOL "Build wxWidgets as shared libraries" FORCE)
if (LINUX)
    set(wxBUILD_TOOLKIT gtk3 CACHE STRING "wxWidgets toolkit" FORCE)
else ()
    set(wxBUILD_TOOLKIT msw CACHE STRING "wxWidgets toolkit" FORCE)
endif ()

# Use bundled static third-party libraries so neither Linux nor Windows binaries depend on external codec/zlib/regex libs.
set(wxUSE_ZLIB    builtin CACHE STRING "Use builtin zlib" FORCE)
set(wxUSE_LIBPNG  builtin CACHE STRING "Use builtin libpng" FORCE)
set(wxUSE_LIBJPEG builtin CACHE STRING "Use builtin libjpeg" FORCE)
set(wxUSE_LIBTIFF builtin CACHE STRING "Use builtin libtiff" FORCE)
set(wxUSE_LIBWEBP builtin CACHE STRING "Use builtin libwebp" FORCE)
set(wxUSE_REGEX   builtin CACHE STRING "Use builtin PCRE2 regex" FORCE)
set(wxUSE_EXPAT   OFF     CACHE STRING "Disable unused Expat XML library" FORCE)

# Disable unused optional wxWidgets features and external desktop/OS library integrations.
set(wxUSE_OPENGL       OFF CACHE BOOL "Disable unused OpenGL support" FORCE)
set(wxUSE_DEBUGREPORT  OFF CACHE BOOL "Disable unused QA debug report" FORCE)
set(wxUSE_LIBSDL       OFF CACHE BOOL "Disable unused SDL audio" FORCE)
set(wxUSE_SOUND        OFF CACHE BOOL "Disable unused wxSound" FORCE)
set(wxUSE_LIBNOTIFY    OFF CACHE BOOL "Disable unused libnotify" FORCE)
set(wxUSE_APPINDICATOR OFF CACHE BOOL "Disable unused appindicator" FORCE)
set(wxUSE_LIBMSPACK    OFF CACHE BOOL "Disable unused libmspack" FORCE)
set(wxUSE_LIBLZMA      OFF CACHE BOOL "Disable unused liblzma" FORCE)
set(wxUSE_SECRETSTORE  OFF CACHE STRING "Disable unused secretstore" FORCE)
set(wxUSE_WEBREQUEST   OFF CACHE BOOL "Disable unused webrequest" FORCE)
set(wxUSE_WEBVIEW      OFF CACHE BOOL "Disable unused webview" FORCE)
set(wxUSE_MEDIACTRL    OFF CACHE BOOL "Disable unused mediactrl" FORCE)
set(wxUSE_XTEST        OFF CACHE BOOL "Disable unused XTest/UIActionSimulator" FORCE)
set(wxUSE_SPELLCHECK   OFF CACHE BOOL "Disable unused spellcheck" FORCE)
set(wxUSE_LIBGNOMEVFS  OFF CACHE BOOL "Disable unused gnomevfs" FORCE)

add_subdirectory("${wx_source_dir}" "${CMAKE_CURRENT_BINARY_DIR}/wxWidgets" EXCLUDE_FROM_ALL)
set(litrealm_wx_libraries wx::core wx::base wx::html)


#################################
### Generated version header  ###
#################################
set(LITREALM_VERSION_HEADER "${CMAKE_SOURCE_DIR}/src/version.h")
set(LITREALM_VERSION_STAMP "${CMAKE_CURRENT_BINARY_DIR}/version.stamp")
set(LITREALM_VERSION_COMMON_ARGS
    -DSOURCE_DIR=${CMAKE_SOURCE_DIR}
    -DTEMPLATE_FILE=${CMAKE_SOURCE_DIR}/cmake/version.h.in
    -DOUTPUT_FILE=${LITREALM_VERSION_HEADER}
    -DSTAMP_FILE=${LITREALM_VERSION_STAMP}
    -DVERSION=${PROJECT_VERSION}
    -DVERSION_MAJOR=${PROJECT_VERSION_MAJOR}
    -DVERSION_MINOR=${PROJECT_VERSION_MINOR}
    -DVERSION_PATCH=${PROJECT_VERSION_PATCH}
)
# Ensure src/version.h exists immediately after configure (for IDEs and dependency scanning).
execute_process(COMMAND ${CMAKE_COMMAND}
                        ${LITREALM_VERSION_COMMON_ARGS}
                        -DBUILD_TYPE=${CMAKE_BUILD_TYPE}
                        -P ${CMAKE_SOURCE_DIR}/cmake/GenerateVersion.cmake
                COMMAND_ERROR_IS_FATAL ANY)

# Refresh commit hash, dirty state, and build date (plus time outside Debug) on every build.
# Track a build-local stamp byproduct so dependent TUs recompile in the same build while `--target clean`
# in one preset never deletes the shared src/version.h.
add_custom_target(generate_version ALL
                  COMMAND ${CMAKE_COMMAND}
                          ${LITREALM_VERSION_COMMON_ARGS}
                          -DBUILD_TYPE=$<CONFIG>
                          -P ${CMAKE_SOURCE_DIR}/cmake/GenerateVersion.cmake
                  BYPRODUCTS "${LITREALM_VERSION_STAMP}"
                  COMMENT "Update src/version.h"
                  VERBATIM)


####################
### Source files ###
####################
file(GLOB SRC_FILES RELATIVE ${CMAKE_SOURCE_DIR} src/*.[ch]*)
file(GLOB_RECURSE SRC_FILES_RGLOB RELATIVE ${CMAKE_SOURCE_DIR}
     src/inpx/*.[ch]*
     src/opds/*.[ch]*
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
set_source_files_properties(src/lib/pugixml/pugixml.cpp src/opds/socket_platform.cpp ${LITREALM_CONVERT_SOURCES} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
# Compile amalgamated CRoaring as C++ so its inline helpers match C++ COMDAT linkage from roaring.hh on MinGW PE/COFF.
set_source_files_properties(src/lib/roaring/roaring.c PROPERTIES LANGUAGE CXX SKIP_PRECOMPILE_HEADERS ON)
list(APPEND SRC_FILES ${SRC_FILES_RGLOB} ${LITREALM_CONVERT_SOURCES} ${LITREALM_VENDOR_SOURCES})

set_source_files_properties(src/main.cpp src/ui/MainFrame.cpp PROPERTIES
    OBJECT_DEPENDS "${LITREALM_VERSION_STAMP}"
)

if (WIN32)
    list(APPEND SRC_FILES winspec/manifest.rc)
    set_source_files_properties(winspec/manifest.rc PROPERTIES
        INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/winspec"
        OBJECT_DEPENDS "${CMAKE_SOURCE_DIR}/winspec/manifest.xml;${CMAKE_SOURCE_DIR}/assets/LitRealm.ico;${LITREALM_VERSION_HEADER};${LITREALM_VERSION_STAMP}"
    )
endif ()


####################
### Build target ###
####################
set(TARGET_NAME LitRealm)
add_executable(${TARGET_NAME} ${SRC_FILES})
add_dependencies(${TARGET_NAME} generate_version)


######################
### Common options ###
######################
target_include_directories(${TARGET_NAME} PRIVATE src)
target_compile_definitions(${TARGET_NAME} PRIVATE MZIP_USE_PCH=1 UTF8PROC_STATIC)
target_link_libraries(${TARGET_NAME} PRIVATE ${litrealm_wx_libraries} stdc++exp)
target_precompile_headers(${TARGET_NAME} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${CMAKE_SOURCE_DIR}/src/pch.hpp>)

target_compile_options(${TARGET_NAME} PRIVATE
                       $<$<AND:$<CONFIG:Release>,$<COMPILE_LANGUAGE:C,CXX>>:-ffunction-sections>
                       $<$<AND:$<CONFIG:Release>,$<COMPILE_LANGUAGE:C,CXX>>:-fdata-sections>
)
target_link_options(${TARGET_NAME} PRIVATE
                    $<$<CONFIG:Release>:-Wl,--gc-sections>
                    $<$<CONFIG:Release>:-Wl,--strip-all>
)


###########################
### OS specific options ###
###########################
if (WIN32)
    set_property(TARGET ${TARGET_NAME} PROPERTY WIN32_EXECUTABLE ON)
    target_link_libraries(${TARGET_NAME} PRIVATE ws2_32 iphlpapi)
    target_link_options(${TARGET_NAME} PRIVATE -static -static-libgcc -static-libstdc++)
else ()
    # Hide both static archive symbols (--exclude-libs) and template instantiations emitted in object files
    # (--version-script) so transitive system C++ libraries (e.g. libicuuc/libstdc++.so.6 pulled by GTK3)
    # never resolve against our statically linked libstdc++.a.
    set(LITREALM_LINUX_VERSION_SCRIPT "${CMAKE_CURRENT_BINARY_DIR}/linux-hide-exports.ver")
    file(GENERATE OUTPUT "${LITREALM_LINUX_VERSION_SCRIPT}" CONTENT "{\n    local: *;\n};\n")

    # LTO is enabled only on Linux: GNU ld on MinGW PE/COFF drops COMDAT thunks when mixing LTO objects
    # with non-LTO static wxWidgets archives.
    target_compile_options(${TARGET_NAME} PRIVATE
                           $<$<AND:$<CONFIG:Release>,$<COMPILE_LANGUAGE:C,CXX>>:-flto=auto>
    )
    target_link_options(${TARGET_NAME} PRIVATE
                        $<$<CONFIG:Release>:-flto=auto>
                        -static-libgcc -static-libstdc++ -Wl,--as-needed -Wl,--exclude-libs,ALL
                        "-Wl,--version-script=${LITREALM_LINUX_VERSION_SCRIPT}"
    )
    if (GTK3_INCLUDE_DIRS)
        target_include_directories(${TARGET_NAME} PRIVATE ${GTK3_INCLUDE_DIRS})
    endif ()

    include(GNUInstallDirs)
    set(LITREALM_INSTALL_DATADIR "${CMAKE_INSTALL_DATADIR}/litrealm")
    install(TARGETS ${TARGET_NAME} RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
    foreach (icon_size 16 32 48 64 128 256)
        install(FILES "${CMAKE_SOURCE_DIR}/assets/LitRealm_${icon_size}x${icon_size}.png"
                DESTINATION "${LITREALM_INSTALL_DATADIR}/assets")
        install(FILES "${CMAKE_SOURCE_DIR}/assets/LitRealm_${icon_size}x${icon_size}.png"
                DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/${icon_size}x${icon_size}/apps"
                RENAME "LitRealm.png"
                COMPONENT desktop)
    endforeach ()
    install(FILES "${CMAKE_SOURCE_DIR}/assets/LitRealm.desktop"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/applications"
            COMPONENT desktop)
    install(FILES "${CMAKE_SOURCE_DIR}/LICENSE.md"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/litrealm")
endif ()


######################################
### Copy assets to build directory ###
######################################
add_custom_command(TARGET ${TARGET_NAME} POST_BUILD
                   COMMAND ${CMAKE_COMMAND}
                           -DASSETS_SRC=${CMAKE_SOURCE_DIR}/assets
                           -DASSETS_DST=$<TARGET_FILE_DIR:${TARGET_NAME}>/assets
                           -P ${CMAKE_SOURCE_DIR}/cmake/CopyAssets.cmake
                   COMMENT "Copy assets to build directory"
                   VERBATIM
)

find_program(MSGFMT_EXECUTABLE msgfmt)

if (MSGFMT_EXECUTABLE)
    # A stamp file carries the dependency on the catalogs: a POST_BUILD step alone would only run
    # when the executable is relinked, so an edited .po would leave a stale .mo behind.
    file(GLOB PO_FILES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/assets/i18n/*/LC_MESSAGES/*.po")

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

    if (NOT WIN32)
        foreach (po_file IN LISTS PO_FILES)
            file(RELATIVE_PATH po_rel "${CMAKE_SOURCE_DIR}/assets/i18n" "${po_file}")
            get_filename_component(po_dir "${po_rel}" DIRECTORY)
            install(FILES "$<TARGET_FILE_DIR:${TARGET_NAME}>/assets/i18n/${po_dir}/litrealm.mo"
                    DESTINATION "${LITREALM_INSTALL_DATADIR}/assets/i18n/${po_dir}")
        endforeach ()
    endif ()
else ()
    message(STATUS "msgfmt has not been found. UI translations will not be compiled.")
endif ()


##############################
### Tests (litrealm_tests) ###
##############################
enable_testing()

file(GLOB TEST_SRC_FILES RELATIVE ${CMAKE_SOURCE_DIR} tests/*.cpp)
set_source_files_properties(tests/test_version.cpp PROPERTIES
    OBJECT_DEPENDS "${LITREALM_VERSION_STAMP}"
)

add_executable(litrealm_tests
    ${TEST_SRC_FILES}
    src/books_common.cpp
    src/books_cover.cpp
    src/books_export.cpp
    src/catalog_facets.cpp
    src/json_lite.cpp
    src/user_library.cpp
    src/inpx/index_cache.cpp
    src/opds/socket_platform.cpp
    src/opds/opds_cache.cpp
    src/opds/opds_index.cpp
    src/opds/opds_feed.cpp
    src/opds/opds_server.cpp
    src/opds/qr_code.cpp
    src/ui/AppPaths.cpp
    src/ui/I18n.cpp
    src/ui/BookSort.cpp
    src/ui/DuplicateGroup.cpp
    src/ui/FacetIndex.cpp
    src/ui/Format.cpp
    src/ui/Genres.cpp
    src/ui/Theme.cpp
    src/ui/SearchService.cpp
    src/ui/CoverService.cpp
    src/ui/ExportService.cpp
    ${LITREALM_CONVERT_SOURCES}
    ${LITREALM_VENDOR_SOURCES}
)

target_include_directories(litrealm_tests PRIVATE src tests)
target_compile_definitions(litrealm_tests PRIVATE MZIP_USE_PCH=1 UTF8PROC_STATIC LITREALM_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
target_link_libraries(litrealm_tests PRIVATE ${litrealm_wx_libraries} stdc++exp)
if (WIN32)
    target_link_libraries(litrealm_tests PRIVATE ws2_32 iphlpapi)
endif ()
target_precompile_headers(litrealm_tests PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${CMAKE_SOURCE_DIR}/src/pch.hpp>)

if (WIN32)
    target_link_options(litrealm_tests PRIVATE -static -static-libgcc -static-libstdc++)
else ()
    target_link_options(litrealm_tests PRIVATE
                        -static-libgcc -static-libstdc++ -Wl,--as-needed -Wl,--exclude-libs,ALL
                        "-Wl,--version-script=${LITREALM_LINUX_VERSION_SCRIPT}"
    )
endif ()

if (TARGET translations)
    add_dependencies(litrealm_tests translations)
endif ()
add_dependencies(litrealm_tests generate_version)

add_test(NAME litrealm_tests COMMAND litrealm_tests)
set_tests_properties(litrealm_tests PROPERTIES TIMEOUT 1800)
