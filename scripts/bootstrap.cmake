# Fetches third-party sources: Tracktion Engine (pinned, shallow) and its nested JUCE submodule, and the C- plugins.
# Safe to re-run. The same on Windows, Linux and macOS:
#
#   cmake -P scripts/bootstrap.cmake
#
# To update Tracktion Engine, change the commit below, rerun this, read
# third_party/tracktion_engine/BREAKING-CHANGES.md, rebuild and run the tests.
cmake_minimum_required(VERSION 3.25)

set(TE_URL    "https://github.com/Tracktion/tracktion_engine.git")
set(TE_COMMIT "38d5a2750367d8a95a58da6d3bbab49823285f24")
set(TE_PATH   "third_party/tracktion_engine")

get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)

find_program(GIT git)
if(NOT GIT)
    message(FATAL_ERROR "git isn't installed, or isn't on PATH.")
endif()

# Runs git (in ROOT unless WORKING_DIRECTORY is given) and stops if it fails.
function(git)
    cmake_parse_arguments(G "" "WORKING_DIRECTORY;OUTPUT" "" ${ARGN})
    if(NOT G_WORKING_DIRECTORY)
        set(G_WORKING_DIRECTORY "${ROOT}")
    endif()
    set(out_args "")
    if(G_OUTPUT)
        set(out_args OUTPUT_VARIABLE out OUTPUT_STRIP_TRAILING_WHITESPACE)
    endif()
    execute_process(COMMAND "${GIT}" ${G_UNPARSED_ARGUMENTS}
        WORKING_DIRECTORY "${G_WORKING_DIRECTORY}"
        RESULT_VARIABLE rc ${out_args})
    if(NOT rc EQUAL 0)
        string(REPLACE ";" " " shown "${G_UNPARSED_ARGUMENTS}")
        message(FATAL_ERROR "git ${shown} failed with exit code ${rc}")
    endif()
    if(G_OUTPUT)
        set(${G_OUTPUT} "${out}" PARENT_SCOPE)
    endif()
endfunction()

if(NOT EXISTS "${ROOT}/.git")
    git(init -b main)
endif()
git(config core.longpaths true)

set(te_full "${ROOT}/${TE_PATH}")

if(NOT EXISTS "${te_full}/.git")
    # git refuses to add a submodule into an existing (even empty) folder.
    if(IS_DIRECTORY "${te_full}")
        file(GLOB children LIST_DIRECTORIES true "${te_full}/*")
        if(NOT children)
            file(REMOVE_RECURSE "${te_full}")
        endif()
    endif()

    set(registered FALSE)
    if(EXISTS "${ROOT}/.gitmodules")
        file(READ "${ROOT}/.gitmodules" gitmodules)
        if(gitmodules MATCHES "url[ \t]*=")
            set(registered TRUE)
        endif()
    endif()

    if(registered)
        # Fresh clone of CDAW: the submodule is registered, just initialise it shallowly.
        git(submodule update --init --depth 1 "${TE_PATH}")
    else()
        # Shallow: the engine's full history is several GB and not needed.
        git(submodule add --depth 1 "${TE_URL}" "${TE_PATH}")
        git(config -f .gitmodules "submodule.${TE_PATH}.shallow" true)
    endif()
endif()

# Undo cmake/PatchTracktion.cmake, which would block the update. The next configure applies it again.
git(-C "${TE_PATH}" checkout --quiet -- modules/tracktion_engine)
git(-C "${TE_PATH}" fetch --depth 1 origin "${TE_COMMIT}")
git(-C "${TE_PATH}" checkout --quiet "${TE_COMMIT}")

# Tracktion's .gitmodules points JUCE at an SSH URL; use HTTPS instead.
git(-C "${TE_PATH}" submodule init)
git(-C "${TE_PATH}" config submodule.modules/juce.url https://github.com/juce-framework/JUCE.git)
# Undo cmake/PatchJUCE.cmake, which would block the update. The next configure applies it again.
if(EXISTS "${te_full}/modules/juce/.git")
    git(-C "${TE_PATH}/modules/juce" checkout --quiet -- modules/juce_gui_basics/native)
endif()
git(-C "${TE_PATH}" submodule update --depth 1)

git(add .gitmodules "${TE_PATH}")

# The plugins' own JUCE submodule stays out (not recursive): CDAW builds them with Tracktion's JUCE.
git(submodule update --init --depth 1 third_party/cdaw-plugins)

git(-C "${TE_PATH}" rev-parse --short HEAD OUTPUT te_rev)
git(-C "${TE_PATH}/modules/juce" rev-parse --short HEAD OUTPUT juce_rev)
message(STATUS "Tracktion Engine: ${te_rev}")
message(STATUS "JUCE:             ${juce_rev}")
