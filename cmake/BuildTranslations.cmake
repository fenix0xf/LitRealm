if(NOT DEFINED ASSETS_SRC OR NOT DEFINED ASSETS_DST OR NOT DEFINED MSGFMT)
    message(FATAL_ERROR "BuildTranslations.cmake requires ASSETS_SRC, ASSETS_DST and MSGFMT")
endif()

file(GLOB PO_FILES RELATIVE "${ASSETS_SRC}/i18n" "${ASSETS_SRC}/i18n/*/LC_MESSAGES/*.po")

foreach(relative IN LISTS PO_FILES)
    get_filename_component(language_dir "${relative}" DIRECTORY)
    get_filename_component(language "${language_dir}" DIRECTORY)
    set(output_dir "${ASSETS_DST}/i18n/${language}/LC_MESSAGES")
    file(MAKE_DIRECTORY "${output_dir}")

    execute_process(
        COMMAND "${MSGFMT}" --check -o "${output_dir}/litrealm.mo" "${ASSETS_SRC}/i18n/${relative}"
        RESULT_VARIABLE result
        ERROR_VARIABLE error
    )

    if(NOT result EQUAL 0)
        message(FATAL_ERROR "msgfmt failed for ${relative}: ${error}")
    endif()
endforeach()
