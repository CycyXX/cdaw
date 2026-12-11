# Copies the CDAW build to dist/CDAW (its executable and the drum maps), on every platform:
#
#   cmake -P scripts/publish.cmake              # the OS's daily build
#   cmake -DPRESET=linux-release -P scripts/publish.cmake
#
# The VST3s for other hosts are installed from cdaw-plugins, by its own install script.
cmake_minimum_required(VERSION 3.25)

get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(plugins "${ROOT}/third_party/cdaw-plugins")

if("${PRESET}" STREQUAL "")
    if(CMAKE_HOST_WIN32)
        set(PRESET "ninja-msvc-relwithdebinfo")
    elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
        set(PRESET "linux-relwithdebinfo")
    else()
        message(FATAL_ERROR "There is no preset for ${CMAKE_HOST_SYSTEM_NAME} yet. Pass -DPRESET=<name>.")
    endif()
endif()

find_program(GIT git REQUIRED)

# CDAW's built-in plugins are compiled from the submodule, so say so if that isn't the latest version.
# Uncommitted changes there are refused: nothing could rebuild what was published.
execute_process(COMMAND "${GIT}" -C "${plugins}" status --porcelain --ignore-submodules
    OUTPUT_VARIABLE dirty OUTPUT_STRIP_TRAILING_WHITESPACE)
if(dirty)
    message(FATAL_ERROR "NOT published: third_party/cdaw-plugins has uncommitted changes. "
                        "Commit them in cdaw-plugins, then run the plugin update.")
endif()

execute_process(COMMAND "${GIT}" -C "${plugins}" rev-parse HEAD OUTPUT_VARIABLE current OUTPUT_STRIP_TRAILING_WHITESPACE)
execute_process(COMMAND "${GIT}" -C "${plugins}" ls-remote origin refs/heads/main
    OUTPUT_VARIABLE remote ERROR_QUIET OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE remote_rc)
string(REGEX MATCH "^[0-9a-f]+" latest "${remote}")
if(NOT latest OR NOT remote_rc EQUAL 0)
    message(WARNING "Couldn't reach GitHub to check for a newer version of the plugins.")
elseif(NOT current STREQUAL latest)
    string(SUBSTRING "${current}" 0 7 current_short)
    string(SUBSTRING "${latest}" 0 7 latest_short)
    message(WARNING "CDAW's plugins aren't the latest (built from ${current_short}, main is ${latest_short}). "
                    "Run the plugin update to move them.")
endif()

set(dist "${ROOT}/dist/CDAW")
execute_process(COMMAND "${CMAKE_COMMAND}" --install "${ROOT}/build/${PRESET}" --component app --prefix "${dist}"
    RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "Install failed (${rc}). Was CDAW built with preset ${PRESET}?")
endif()
message(STATUS "Published to ${dist}")
