# JUCE's X11 back end drops horizontal scrolling (a tilt wheel, a side wheel or a two-finger swipe, which
# arrive as X buttons 6 and 7). JUCE is fetched, not part of this repository, so it's patched here, at
# configure time, which every build goes through. Safe to re-run. scripts/bootstrap.cmake undoes it before
# updating JUCE.

# Replaces `from` with `to` in `file_var`'s text, stopping if a new JUCE no longer has `from`.
# (A function, not a macro: a macro would re-read the quotes and backslashes in the C++.)
function(cdaw_patch file_var from to)
    string(FIND "${${file_var}}" "${from}" at)
    if(at EQUAL -1)
        message(FATAL_ERROR "${CMAKE_CURRENT_LIST_FILE} doesn't match the source it patches any more: ${from}")
    endif()
    string(REPLACE "${from}" "${to}" patched "${${file_var}}")
    set(${file_var} "${patched}" PARENT_SCOPE)
endfunction()

# file(READ) drops the CRs of JUCE's CRLF line endings: put them back, so git shows only the real changes.
function(cdaw_write_crlf file text)
    string(REPLACE "\n" "\r\n" text "${text}")
    file(WRITE "${file}" "${text}")
endfunction()

function(cdaw_patch_juce juce_dir)
    set(file "${juce_dir}/modules/juce_gui_basics/native/juce_XWindowSystem_linux.cpp")
    file(READ "${file}" text)

    if(text MATCHES "WheelLeft")
        return()
    endif()

    # The button codes JUCE uses internally. 6 and 7 are taken by Back and Forward, hence 8 and 9.
    cdaw_patch(text "ForwardButton = 7"
                    "ForwardButton = 7,\n        WheelLeft = 8,\n        WheelRight = 9")

    # X buttons 6 and 7, which JUCE maps to nothing.
    cdaw_patch(text "Keys::NoButton,\n                                            Keys::NoButton,\n                                            Keys::BackButton"
                    "Keys::WheelLeft,\n                                            Keys::WheelRight,\n                                            Keys::BackButton")

    cdaw_patch(text "case Keys::LeftButton:      handleButtonPressEvent"
                    "case Keys::WheelLeft:       handleWheelEvent (peer, buttonPressEvent, 0.0f,  50.0f / 256.0f); break;\n            case Keys::WheelRight:      handleWheelEvent (peer, buttonPressEvent, 0.0f, -50.0f / 256.0f); break;\n            case Keys::LeftButton:      handleButtonPressEvent")
    cdaw_patch(text "buttonPressEvent,  50.0f / 256.0f); break;\n            case Keys::WheelDown"
                    "buttonPressEvent,  50.0f / 256.0f, 0.0f); break;\n            case Keys::WheelDown")
    cdaw_patch(text "buttonPressEvent, -50.0f / 256.0f); break;\n            case Keys::WheelLeft"
                    "buttonPressEvent, -50.0f / 256.0f, 0.0f); break;\n            case Keys::WheelLeft")

    # handleWheelEvent takes both axes.
    cdaw_patch(text "const XButtonPressedEvent& buttonPressEvent, float amount) const"
                    "const XButtonPressedEvent& buttonPressEvent, float amount, float amountX) const")
    cdaw_patch(text "wheel.deltaX = 0.0f;\n    wheel.deltaY = amount;"
                    "wheel.deltaX = amountX;\n    wheel.deltaY = amount;")

    set(header_file "${juce_dir}/modules/juce_gui_basics/native/juce_XWindowSystem_linux.h")
    file(READ "${header_file}" header)
    if(NOT header MATCHES "float, float")
        cdaw_patch(header "const XButtonPressedEvent&, float) const;"
                          "const XButtonPressedEvent&, float, float) const;")
        cdaw_write_crlf("${header_file}" "${header}")
    endif()

    cdaw_write_crlf("${file}" "${text}")
    message(STATUS "Patched JUCE: horizontal scrolling on X11")
endfunction()
