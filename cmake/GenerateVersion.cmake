if(NOT DEFINED SOURCE_DIR OR NOT DEFINED TEMPLATE_FILE OR NOT DEFINED OUTPUT_FILE
   OR NOT DEFINED VERSION OR "${VERSION}" STREQUAL "")
    message(FATAL_ERROR "GenerateVersion.cmake requires non-empty SOURCE_DIR, TEMPLATE_FILE, OUTPUT_FILE, and VERSION")
endif()

set(LITREALM_VERSION "${VERSION}")
if(DEFINED VERSION_MAJOR AND NOT "${VERSION_MAJOR}" STREQUAL "")
    set(LITREALM_VERSION_MAJOR "${VERSION_MAJOR}")
else()
    set(LITREALM_VERSION_MAJOR 0)
endif()
if(DEFINED VERSION_MINOR AND NOT "${VERSION_MINOR}" STREQUAL "")
    set(LITREALM_VERSION_MINOR "${VERSION_MINOR}")
else()
    set(LITREALM_VERSION_MINOR 0)
endif()
if(DEFINED VERSION_PATCH AND NOT "${VERSION_PATCH}" STREQUAL "")
    set(LITREALM_VERSION_PATCH "${VERSION_PATCH}")
else()
    set(LITREALM_VERSION_PATCH 0)
endif()

set(LITREALM_GIT_HASH "unknown")
set(LITREALM_GIT_DIRTY 0)
set(LITREALM_GIT_REVISION "unknown")

find_program(GIT_EXECUTABLE git)
if(GIT_EXECUTABLE AND EXISTS "${SOURCE_DIR}/.git")
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" rev-parse --show-toplevel
        WORKING_DIRECTORY "${SOURCE_DIR}"
        RESULT_VARIABLE git_top_rc
        OUTPUT_VARIABLE git_top_out
        ERROR_QUIET
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    file(REAL_PATH "${SOURCE_DIR}" real_source_dir)
    set(in_own_repo FALSE)
    if(git_top_rc EQUAL 0 AND NOT "${git_top_out}" STREQUAL "")
        file(REAL_PATH "${git_top_out}" real_git_top)
        if("${real_git_top}" STREQUAL "${real_source_dir}")
            set(in_own_repo TRUE)
        endif()
    endif()

    if(in_own_repo)
        execute_process(
            COMMAND "${GIT_EXECUTABLE}" rev-parse --short HEAD
            WORKING_DIRECTORY "${SOURCE_DIR}"
            RESULT_VARIABLE git_hash_rc
            OUTPUT_VARIABLE git_hash_out
            ERROR_QUIET
            OUTPUT_STRIP_TRAILING_WHITESPACE
        )
        if(git_hash_rc EQUAL 0 AND NOT "${git_hash_out}" STREQUAL "")
            execute_process(
                COMMAND "${GIT_EXECUTABLE}" status --porcelain --untracked-files=normal
                WORKING_DIRECTORY "${SOURCE_DIR}"
                RESULT_VARIABLE git_status_rc
                OUTPUT_VARIABLE git_status_out
                ERROR_QUIET
                OUTPUT_STRIP_TRAILING_WHITESPACE
            )
            if(git_status_rc EQUAL 0)
                set(LITREALM_GIT_HASH "${git_hash_out}")
                if(NOT "${git_status_out}" STREQUAL "")
                    set(LITREALM_GIT_DIRTY 1)
                    set(LITREALM_GIT_REVISION "${LITREALM_GIT_HASH}-dirty")
                else()
                    set(LITREALM_GIT_REVISION "${LITREALM_GIT_HASH}")
                endif()
            endif()
        endif()
    endif()
endif()

string(TIMESTAMP full_timestamp "%Y-%m-%d %H:%M:%S")
string(SUBSTRING "${full_timestamp}" 0 10 LITREALM_BUILD_DATE)
if(DEFINED BUILD_TYPE AND "${BUILD_TYPE}" STREQUAL "Debug")
    set(LITREALM_BUILD_TIME "")
    set(LITREALM_BUILD_TIMESTAMP "${LITREALM_BUILD_DATE}")
else()
    string(SUBSTRING "${full_timestamp}" 11 8 LITREALM_BUILD_TIME)
    set(LITREALM_BUILD_TIMESTAMP "${full_timestamp}")
endif()

string(RANDOM LENGTH 12 ALPHABET "0123456789abcdef" tmp_suffix)
set(tmp_file "${OUTPUT_FILE}.tmp.${tmp_suffix}")
configure_file("${TEMPLATE_FILE}" "${tmp_file}" @ONLY)

set(need_replace TRUE)
if(EXISTS "${OUTPUT_FILE}")
    file(READ "${OUTPUT_FILE}" old_content)
    file(READ "${tmp_file}" new_content)
    if("${old_content}" STREQUAL "${new_content}")
        set(need_replace FALSE)
    endif()
endif()

if(need_replace)
    file(RENAME "${tmp_file}" "${OUTPUT_FILE}")
else()
    file(REMOVE "${tmp_file}")
endif()

if(DEFINED STAMP_FILE AND NOT "${STAMP_FILE}" STREQUAL "")
    if(need_replace OR NOT EXISTS "${STAMP_FILE}")
        file(TOUCH "${STAMP_FILE}")
    endif()
endif()
