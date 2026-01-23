cmake_minimum_required(VERSION 4.1)

project(LitRealm LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS ON)

# find libraries
find_package(wxWidgets REQUIRED COMPONENTS core base)

# source files
file(GLOB SRC_FILES RELATIVE ${CMAKE_SOURCE_DIR}
     src/*.[c,h]pp
     src/ui/*.[c,h]pp
     src/ui/assets/*.[c,h]pp
     src/ui/gen/*.[c,h]pp
)

# build target
set(TARGET_NAME LitRealm)
add_executable(${TARGET_NAME} ${SRC_FILES})
target_include_directories(${TARGET_NAME} PRIVATE src)
#target_compile_definitions(${TARGET_NAME} PRIVATE )

target_compile_options(${TARGET_NAME} PRIVATE
                       $<$<CONFIG:Release>:-flto=auto>
                       $<$<CONFIG:Release>:-ffunction-sections>
                       $<$<CONFIG:Release>:-fdata-sections>
)

target_link_options(${TARGET_NAME} PRIVATE
#                    -static
#                    -static-libgcc
#                    -static-libstdc++
                    $<$<CONFIG:Release>:-flto=auto>
                    $<$<CONFIG:Release>:-Wl,--gc-sections>
                    $<$<CONFIG:Release>:-Wl,--strip-all>
                    $<$<CONFIG:Release>:-s>
)

target_link_libraries(${TARGET_NAME} PRIVATE
#                      stdc++exp # for std::stacktrace
                      wxWidgets::wxWidgets
)

target_precompile_headers(${TARGET_NAME} PRIVATE src/pch.hpp)
