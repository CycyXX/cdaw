# Loop playback: Tracktion refuses to play with Loop on and no loop range, and always starts inside the
# loop. In CDAW, Play starts at the cursor: it loops from there if a loop range is ahead (or around the
# cursor), and plays straight on if there's none or the cursor is past it. With no range, Record works
# as with Loop off too. Like cmake/PatchJUCE.cmake,
# this patches a fetched source at configure time. Safe to re-run; scripts/bootstrap.cmake undoes it.
# Uses cdaw_patch from PatchJUCE.cmake.

function(cdaw_patch_tracktion te_dir)
    set(playback "${te_dir}/modules/tracktion_engine/playback")

    # --- The transport ---------------------------------------------------------------------------------
    set(file "${playback}/tracktion_TransportControl.cpp")
    file(READ "${file}" text)

    if(NOT text MATCHES "followLoop")
        # What the play head does about the loop while it's running.
        cdaw_patch(text [==[    void setUserIsDragging (bool isDragging)
    {]==] [==[    // CDAW: a loop that's ahead is rolled in to; one that's missing or behind the cursor is ignored.
    void followLoop (TimePosition cursor)
    {
        if (auto ph = getNodePlayHead())
        {
            const auto range = transport.getLoopRange();
            const bool loops = transport.looping && range.getLength() >= 0.01s && cursor < range.getEnd()
                                && (ph->isLooping() || ! transport.isRecording()); // see stopRollingIn
            setLoopTimes (loops, loops ? range : TimeRange());

            if (loops && cursor < range.getStart() && ! ph->isRollingIntoLoop())
                setRollInToLoop (cursor);
        }
    }

    // CDAW: for punching in ahead of the loop: that recording isn't a loop recording.
    void stopRollingIn()
    {
        if (auto ph = getNodePlayHead())
            if (ph->isRollingIntoLoop())
                setLoopTimes (false, {});
    }

    void setUserIsDragging (bool isDragging)
    {]==])

        # Play.
        cdaw_patch(text [==[        if (looping)
        {
            const auto cursorPos = position.get();
            const auto loopRange = getLoopRange();

            if (cursorPos < loopRange.getStart()
                || cursorPos > loopRange.getEnd() - 0.1s)
            {
                position = loopRange.getStart();
            }

            transportState->startTime = loopRange.getStart();
            transportState->endTime   = loopRange.getEnd();

            if (transportState->endTime < transportState->startTime + 0.01s)
            {
                engine.getUIBehaviour().showWarningMessage (TRANS("Can't play in loop mode unless the in/out markers are further apart"));
                return;
            }
        }]==] [==[        // CDAW: play from the cursor; loop only if there's a loop range that it will reach
        const auto loopRange = getLoopRange();
        const bool loops = looping && loopRange.getLength() >= 0.01s && position.get() < loopRange.getEnd();

        if (loops)
        {
            transportState->startTime = loopRange.getStart();
            transportState->endTime   = loopRange.getEnd();
        }]==])

        cdaw_patch(text [==[            playHeadWrapper->play ({ transportState->startTime, transportState->endTime }, looping);
]==] [==[            playHeadWrapper->play ({ transportState->startTime, transportState->endTime }, loops);

            if (loops && position.get() < loopRange.getStart())
                playHeadWrapper->setRollInToLoop (position);
]==])

        # The loop range or the Loop button changing while it plays.
        cdaw_patch(text [==[        if (looping)
        {
            auto lr = getLoopRange();
            lr = lr.withEnd (std::max (lr.getEnd(), lr.getStart() + 0.001s));
            playHeadWrapper->setLoopTimes (true, lr);
        }
        else
        {
            playHeadWrapper->setLoopTimes (false, {});
        }]==] [==[        playHeadWrapper->followLoop (isPlaying() ? playHeadWrapper->getPosition() : position.get());]==])

        # Moving the cursor while it plays: anywhere, not only inside the loop.
        cdaw_patch(text [==[    if (isPlaying() && looping)
    {
        auto range = getLoopRange();
        newPos = juce::jlimit (range.getStart(), range.getEnd(), newPos);
    }
    else
    {
        const auto minStartTime = edit.tempoSequence.toTime (-BeatPosition::fromBeats (edit.getNumCountInBeats())) - 0.5s;
        newPos = juce::jlimit (minStartTime, Edit::getMaximumEditEnd(), newPos);
    }]==] [==[    // CDAW: no clamping to the loop
    const auto minStartTime = edit.tempoSequence.toTime (-BeatPosition::fromBeats (edit.getNumCountInBeats())) - 0.5s;
    newPos = juce::jlimit (minStartTime, Edit::getMaximumEditEnd(), newPos);]==])

        cdaw_patch(text [==[    if (playbackContext != nullptr)
        playHeadWrapper->setPosition (newPos);

    position = newPos;
]==] [==[    if (playbackContext != nullptr)
    {
        if (isPlaying())
            playHeadWrapper->followLoop (newPos);

        playHeadWrapper->setPosition (newPos);
    }

    position = newPos;
]==])

        # Record from stopped, with no loop range: as if Loop were off, not refused as too short a loop.
        cdaw_patch(text [==[                if (looping)
                {
                    if (loopRange.getLength() < 2s)]==] [==[                const bool loopRecording = looping && loopRange.getLength() >= 0.01s; // CDAW

                if (loopRecording)
                {
                    if (loopRange.getLength() < 2s)]==])

        cdaw_patch(text [==[                    if (looping)
                    {
                        // The order of this is critical]==] [==[                    if (loopRecording)
                    {
                        // The order of this is critical]==])

        # Record pressed while playing.
        cdaw_patch(text [==[                punchInPoint = playbackContext->getSyncPoint();
]==] [==[                playHeadWrapper->stopRollingIn();
                punchInPoint = playbackContext->getSyncPoint();
]==])

        file(WRITE "${file}" "${text}")
        message(STATUS "Patched Tracktion: loop playback")
    endif()

    # --- Recordings ------------------------------------------------------------------------------------
    # They're cut into takes if the Loop button is on. It can now be on while playback isn't looping (and
    # with no loop range, cutting divides by zero), so ask the play head what it's really doing.
    set(file "${playback}/tracktion_EditPlaybackContext.cpp")
    file(READ "${file}" text)

    if(NOT text MATCHES "CDAW")
        cdaw_patch(text "params.isLooping = transport.looping;" "params.isLooping = isLooping(); // CDAW")
        file(WRITE "${file}" "${text}")
    endif()

    foreach(name devices/tracktion_InputDevice.cpp devices/tracktion_WaveInputDevice.cpp)
        set(file "${playback}/${name}")
        file(READ "${file}" text)

        if(NOT text MATCHES "CDAW")
            cdaw_patch(text "params.isLooping = context.transport.looping;" "params.isLooping = context.isLooping(); // CDAW")
            file(WRITE "${file}" "${text}")
        endif()
    endforeach()

    # --- Monitoring is the track's, not the input's ----------------------------------------------------
    # Tracktion keeps the monitor mode (auto / on / off) per input device, so tracks sharing an input
    # switched together. A track's "cdawMonitor" property decides instead; without one, the track
    # follows its record-enable, as "auto" did.
    set(file "${playback}/devices/tracktion_InputDevice.cpp")
    file(READ "${file}" text)

    if(NOT text MATCHES "cdawMonitor")
        cdaw_patch(text "        switch (owner.getMonitorMode())
        {
            case InputDevice::MonitorMode::on:          return true;
            case InputDevice::MonitorMode::automatic:   return isRecordingEnabled (t.itemID);
            case InputDevice::MonitorMode::off:         return false;
        };"
"        if (auto setting = t.state[juce::Identifier (\"cdawMonitor\")]; ! setting.isVoid())   // CDAW
            return (bool) setting;

        return isRecordingEnabled (t.itemID);")
        file(WRITE "${file}" "${text}")
        message(STATUS "Patched Tracktion: monitoring per track")
    endif()

    # --- The track's old clips while recording over them --------------------------------------------------
    # The muting node only listens to the inputs that were armed when the graph was built, but arming
    # rebuilds the graph only when monitoring changes with it. With monitoring Off or On the node never
    # listened, and the old take kept playing under the new recording. Listen to every input of the track:
    # shouldTrackContentsBeMuted() itself says, block by block, whether one is really recording.
    set(file "${playback}/graph/tracktion_TrackMutingNode.cpp")
    file(READ "${file}" text)

    if(NOT text MATCHES "CDAW")
        cdaw_patch(text "if (in->isRecordingActive (t.itemID) && in->getTargets().contains (at->itemID))"
                        "if (in->getTargets().contains (at->itemID)) // CDAW")
        file(WRITE "${file}" "${text}")
        message(STATUS "Patched Tracktion: old clips mute while recording")
    endif()

    set(file "${te_dir}/modules/tracktion_engine/model/edit/tracktion_EditUtilities.cpp")
    file(READ "${file}" text)

    if(NOT text MATCHES "CDAW")
        cdaw_patch(text "params.isLooping = transport.looping;"
                        "params.isLooping = transport.getCurrentPlaybackContext() != nullptr\n                        && transport.getCurrentPlaybackContext()->isLooping(); // CDAW")
        file(WRITE "${file}" "${text}")
    endif()
endfunction()
