if(NOT DEFINED ASSETS_SRC OR NOT DEFINED ASSETS_DST)
    message(FATAL_ERROR "CopyAssets.cmake requires ASSETS_SRC and ASSETS_DST")
endif()

# Exclude any stray source-tree .mo files so build-compiled catalogs are never overwritten.
file(COPY "${ASSETS_SRC}/"
     DESTINATION "${ASSETS_DST}"
     PATTERN "*.mo" EXCLUDE)
