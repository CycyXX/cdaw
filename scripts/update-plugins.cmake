# Moves third_party/cdaw-plugins to the latest main of cdaw-plugins, then rebuilds and publishes CDAW.
# The move is left staged: commit it to keep it, as CDAW's other changes are.
#
#   cmake -P scripts/update-plugins.cmake
#
# Update-Plugins.bat / Update-Plugins.sh (and CDAW's Plugins > Check for Plugin Updates) wait for CDAW to
# close first, run this, and start CDAW again. On Windows the MSVC compiler has to be on PATH (the .bat does that).
cmake_minimum_required(VERSION 3.25)

get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(plugins "${ROOT}/third_party/cdaw-plugins")

find_program(GIT git REQUIRED)

function(git_in dir)
    execute_process(COMMAND "${GIT}" -C "${dir}" ${ARGN} RESULT_VARIABLE rc
        OUTPUT_VARIABLE out OUTPUT_STRIP_TRAILING_WHITESPACE)
    set(GIT_RC "${rc}" PARENT_SCOPE)
    set(GIT_OUT "${out}" PARENT_SCOPE)
endfunction()

git_in("${plugins}" status --porcelain --ignore-submodules)
if(GIT_OUT)
    message(FATAL_ERROR "NOT updated: third_party/cdaw-plugins has uncommitted changes, which this would mix up "
                        "with the new version.\nCommit them in cdaw-plugins, or discard them there, and run this again.")
endif()

git_in("${plugins}" rev-parse --short HEAD)
set(before "${GIT_OUT}")

git_in("${plugins}" fetch --quiet --depth 1 origin main)
if(NOT GIT_RC EQUAL 0)
    message(FATAL_ERROR "Couldn't fetch the plugins from GitHub.")
endif()
git_in("${plugins}" checkout --quiet --detach FETCH_HEAD)
if(NOT GIT_RC EQUAL 0)
    message(FATAL_ERROR "Couldn't move to the new version of the plugins.")
endif()
git_in("${plugins}" rev-parse --short HEAD)
set(after "${GIT_OUT}")

git_in("${ROOT}" add third_party/cdaw-plugins)
if(before STREQUAL after)
    message(STATUS "The plugins are already the latest (${after}).")
else()
    message(STATUS "Moved the plugins from ${before} to ${after}. Commit this in CDAW to keep it.")
endif()

foreach(step build publish)
    set(args "")
    if(step STREQUAL "build")
        set(args -DTARGET=CDAW)
    endif()
    execute_process(COMMAND "${CMAKE_COMMAND}" ${args} -P "${CMAKE_CURRENT_LIST_DIR}/${step}.cmake" RESULT_VARIABLE rc)
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "The ${step} step failed (${rc}).")
    endif()
endforeach()
