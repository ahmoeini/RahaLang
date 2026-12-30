if(NOT DEFINED BUILD_DIR)
    message(FATAL_ERROR "BUILD_DIR is required")
endif()

set(website "${BUILD_DIR}/website")
foreach(required index.html docs.html packages.html server.html download.html style.css download.js downloads/RahaLang.zip)
    if(NOT EXISTS "${website}/${required}")
        message(FATAL_ERROR "Missing website output: ${required}")
    endif()
endforeach()

if(NOT EXISTS "${BUILD_DIR}/RahaLang.zip")
    message(FATAL_ERROR "Missing distribution archive: RahaLang.zip")
endif()

file(SIZE "${BUILD_DIR}/RahaLang.zip" zip_size)
if(zip_size LESS 1000)
    message(FATAL_ERROR "Distribution archive is unexpectedly small: ${zip_size}")
endif()
