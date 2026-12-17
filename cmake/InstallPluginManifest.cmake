# InstallPluginManifest.cmake — Stamp installed plugin manifest.json with release/git metadata
#
# Expected -D variables:
#   SRC_MANIFEST   : path to source modules/<tb>/manifest.json
#   SRC_MODULE_DIR : path to source modules/<tb> git directory
#   DEST_MANIFEST  : destination path <prefix>/modules/<tb>/manifest.json
#   PKG_NAME       : short toolbox name (e.g. "signal", "cas")
#   VERSION_REF    : version tag or git ref (default "main")

if(NOT DEFINED VERSION_REF OR VERSION_REF STREQUAL "")
    set(VERSION_REF "main")
endif()

set(SHORT_SHA "unknown")
if(DEFINED SRC_MODULE_DIR AND EXISTS "${SRC_MODULE_DIR}")
    find_package(Git QUIET)
    if(GIT_FOUND)
        execute_process(
            COMMAND "${GIT_EXECUTABLE}" -C "${SRC_MODULE_DIR}" rev-parse --short HEAD
            OUTPUT_VARIABLE _git_sha
            OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_QUIET
            RESULT_VARIABLE _git_rc
        )
        if(_git_rc EQUAL 0 AND NOT _git_sha STREQUAL "")
            set(SHORT_SHA "${_git_sha}")
        endif()
    endif()
endif()

if(VERSION_REF MATCHES "^[vV][0-9]")
    set(RESOLVED_VERSION "${VERSION_REF}")
elseif(NOT SHORT_SHA STREQUAL "unknown")
    set(RESOLVED_VERSION "${VERSION_REF}@${SHORT_SHA}")
else()
    set(RESOLVED_VERSION "${VERSION_REF}")
endif()

file(READ "${SRC_MANIFEST}" _manifest_json)

set(_stamp_fields
    "  \"abi_version\": 3,\n  \"resolved_version\": \"${RESOLVED_VERSION}\",\n  \"ref\": \"${VERSION_REF}\",\n  \"commit\": \"${SHORT_SHA}\",\n  \"git_url\": \"https://github.com/numkit/${PKG_NAME}.git\","
)

string(REGEX REPLACE "^([ \t\r\n]*\\{)" "\\1\n${_stamp_fields}" _stamped_json "${_manifest_json}")

get_filename_component(_dest_dir "${DEST_MANIFEST}" DIRECTORY)
file(MAKE_DIRECTORY "${_dest_dir}")
file(WRITE "${DEST_MANIFEST}" "${_stamped_json}")
