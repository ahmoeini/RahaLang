# Builds the static project website under <build>/website and packages a
# downloadable distribution archive at <build>/RahaLang.zip.
#
# Invoked by CMake with:
#   -DSOURCE_DIR=<repo root>
#   -DBUILD_DIR=<build dir>
#   -DRAHA_BIN=<path to built raha executable>

if(NOT DEFINED SOURCE_DIR OR NOT DEFINED BUILD_DIR OR NOT DEFINED RAHA_BIN)
    message(FATAL_ERROR "SOURCE_DIR, BUILD_DIR and RAHA_BIN are required")
endif()

set(website_out "${BUILD_DIR}/website")
set(dist_root "${BUILD_DIR}/dist")
set(dist_dir "${dist_root}/RahaLang")
set(zip_path "${BUILD_DIR}/RahaLang.zip")

file(REMOVE_RECURSE "${website_out}")
file(MAKE_DIRECTORY "${website_out}")
file(COPY "${SOURCE_DIR}/website/" DESTINATION "${website_out}")

file(REMOVE_RECURSE "${dist_root}")
file(MAKE_DIRECTORY "${dist_dir}")
file(COPY "${RAHA_BIN}" DESTINATION "${dist_dir}")
file(COPY "${SOURCE_DIR}/README.md" DESTINATION "${dist_dir}")
file(COPY "${SOURCE_DIR}/packagemanager-server"
     DESTINATION "${dist_dir}/packagemanager-server")
file(COPY "${SOURCE_DIR}/examples/packages"
     DESTINATION "${dist_dir}/examples/packages")
file(COPY "${website_out}" DESTINATION "${dist_dir}/website")

# Do not include build/website/downloads inside the archive itself.
file(REMOVE_RECURSE "${dist_dir}/website/downloads")

file(REMOVE "${zip_path}")
execute_process(
    COMMAND "${CMAKE_COMMAND}" -E tar cf "${zip_path}" --format=zip RahaLang
    WORKING_DIRECTORY "${dist_root}"
    RESULT_VARIABLE tar_result
)
if(NOT tar_result EQUAL 0)
    message(FATAL_ERROR "Failed to create ${zip_path}")
endif()

# Make the package available from the download page as well.
file(MAKE_DIRECTORY "${website_out}/downloads")
file(COPY "${zip_path}" DESTINATION "${website_out}/downloads")
message(STATUS "Website built at ${website_out}")
message(STATUS "Distribution archive at ${zip_path}")
