# Configures and builds CDAW, the same way on every platform. Run from anywhere:
#
#   cmake -P scripts/build.cmake                              # the daily build for this OS
#   cmake -DPRESET=linux-debug -DTEST=ON -P scripts/build.cmake
#   cmake -DTARGET=CDAW_Tests -DTEST=ON -P scripts/build.cmake
#
# Options (all optional):
#   PRESET   a configure/build/test preset from CMakePresets.json (default: the OS's daily build)
#   TARGET   build only this target
#   TEST     ON: run ctest afterwards
#   FRESH    ON: reconfigure from scratch
#
# On Windows the MSVC compiler has to be on PATH first: scripts/build.ps1 does that, then calls this.
# On Linux, scripts/build.sh is the same with nicer arguments.
cmake_minimum_required(VERSION 3.25)

get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)

if("${PRESET}" STREQUAL "")
    if(CMAKE_HOST_WIN32)
        set(PRESET "ninja-msvc-relwithdebinfo")
    elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
        set(PRESET "linux-relwithdebinfo")
    else()
        message(FATAL_ERROR "There is no preset for ${CMAKE_HOST_SYSTEM_NAME} yet. Pass -DPRESET=<name> "
                            "(see CMakePresets.json), or add one.")
    endif()
endif()

# A clone made without --recursive has empty submodule folders: fetch them before configuring.
if(NOT EXISTS "${ROOT}/third_party/tracktion_engine/modules/juce/CMakeLists.txt"
   OR NOT EXISTS "${ROOT}/third_party/cdaw-plugins/CMakeLists.txt")
    message(STATUS "Third-party sources missing: running scripts/bootstrap.cmake")
    execute_process(COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_CURRENT_LIST_DIR}/bootstrap.cmake" RESULT_VARIABLE rc)
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "Bootstrap failed (${rc})")
    endif()
endif()

function(run what)
    execute_process(COMMAND ${ARGN} WORKING_DIRECTORY "${ROOT}" RESULT_VARIABLE rc)
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "${what} failed (${rc})")
    endif()
endfunction()

set(configure_args --preset "${PRESET}")
if("${FRESH}")
    list(APPEND configure_args --fresh)
endif()
run("CMake configure" "${CMAKE_COMMAND}" ${configure_args})

set(build_args --build --preset "${PRESET}")
if(NOT "${TARGET}" STREQUAL "")
    list(APPEND build_args --target "${TARGET}")
endif()
# Keep going: report every error in one pass.
list(APPEND build_args -- -k 0)
run("Build" "${CMAKE_COMMAND}" ${build_args})

if("${TEST}")
    get_filename_component(bindir "${CMAKE_COMMAND}" DIRECTORY)
    find_program(CTEST ctest HINTS "${bindir}" REQUIRED)
    run("Tests" "${CTEST}" --preset "${PRESET}")
endif()
