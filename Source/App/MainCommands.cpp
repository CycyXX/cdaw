// Command definitions and handlers for MainComponent (split out to keep files readable).

#include "MainComponent.h"
#include "AppContext.h"
#include "../Commands/CommandIDs.h"
#include "../UI/Project/MissingFilesDialog.h"
#include "../Engine/AudioDeviceSetup.h"
#include "../Engine/CDAWEngine.h"
#include "../Model/ClipOps.h"
#include "../Model/CompOps.h"
#include "../Model/GroupEdit.h"
#include "../Model/ProjectSession.h"
#include "../Model/TrackOps.h"
#include "../Model/TempoOps.h"
#include "../UI/Arrange/ArrangeView.h"
#include "../UI/Common/StatusBar.h"
#include "../UI/Plugins/PluginMenus.h"
#include "../UI/LowerZone.h"
#include "../UI/Export/ExportDialog.h"
#include "../UI/Settings/PreferencesDialog.h"
#include "../UI/Transport/MetronomePanel.h"
#include "../UI/Transport/TransportBar.h"

namespace cdaw
{
    namespace
    {
        /** JUCE's X11 code reports the numpad keys as the plain characters ('*', '/', '0'...), so on
            Linux the KeyPress::numberPad* codes never match what's pressed. Bind the characters too. */
        void addLinuxNumpadKey ([[maybe_unused]] juce::ApplicationCommandInfo& info, [[maybe_unused]] int character)
        {
           #if JUCE_LINUX
            info.addDefaultKeypress (character, 0);
           #endif
        }
    }

    void MainComponent::getAllCommands (juce::Array<juce::CommandID>& c)
    {
        const juce::CommandID ids[] = {
            CommandIDs::newProject, CommandIDs::openProject, CommandIDs::saveProject, CommandIDs::saveProjectAs,
            CommandIDs::revealProjectFolder, CommandIDs::locateMissingFiles, CommandIDs::showAudioSettings, CommandIDs::showPreferences, CommandIDs::importAudio,
            CommandIDs::importMidi, CommandIDs::exportMixdown, CommandIDs::exportStems, CommandIDs::exportMidi,
            CommandIDs::importDawProject, CommandIDs::exportDawProject, CommandIDs::saveNewVersion, CommandIDs::saveAsTemplate,
            CommandIDs::importCubaseProject, CommandIDs::reconnectAudioDevice, juce::StandardApplicationCommandIDs::quit,

            CommandIDs::undo, CommandIDs::redo, CommandIDs::deleteSelection, CommandIDs::duplicate,
            CommandIDs::selectAll, CommandIDs::deselectAll, CommandIDs::splitAtCursor, CommandIDs::muteClips,
            CommandIDs::deleteRangeCloseGap, CommandIDs::nudgeLeft, CommandIDs::nudgeRight,
            CommandIDs::toggleSnap, CommandIDs::gridFiner, CommandIDs::gridCoarser,
            CommandIDs::crossfadeClips, CommandIDs::toggleClipLoop, CommandIDs::resetClipGain, CommandIDs::addSection,

            CommandIDs::playStop, CommandIDs::stop, CommandIDs::record, CommandIDs::abortRecording,
            CommandIDs::returnToStart, CommandIDs::gotoEnd, CommandIDs::toggleLoop, CommandIDs::togglePunch,
            CommandIDs::toggleClick, CommandIDs::toggleCountIn, CommandIDs::toggleFollowPlayhead,
            CommandIDs::setLoopToSelection, CommandIDs::addMarker, CommandIDs::nextMarker, CommandIDs::prevMarker, CommandIDs::toggleReturnOnStop, CommandIDs::metronomeSettings,

            CommandIDs::zoomIn, CommandIDs::zoomOut, CommandIDs::zoomToFit,
            CommandIDs::zoomInVertical, CommandIDs::zoomOutVertical,

            CommandIDs::addAudioTrack, CommandIDs::addStereoAudioTrack, CommandIDs::addInstrumentTrack, CommandIDs::addFxTrack,
            CommandIDs::addGroupTrack, CommandIDs::addFolderTrack, CommandIDs::deleteTrack, CommandIDs::duplicateTrack,
            CommandIDs::moveTrackUp, CommandIDs::moveTrackDown,
            CommandIDs::toggleArm, CommandIDs::toggleMute, CommandIDs::toggleSolo,
            CommandIDs::toggleGroupEdit, CommandIDs::groupSelectedTracks,

            CommandIDs::nextTake, CommandIDs::prevTake, CommandIDs::toggleTakeLanes,
            CommandIDs::unpackTakes, CommandIDs::deleteUnusedTakes, CommandIDs::flattenTakes,

            CommandIDs::toolSelect, CommandIDs::toolRange, CommandIDs::toolSplit,
            CommandIDs::toolDraw, CommandIDs::toolErase, CommandIDs::toolMute,

            CommandIDs::openPluginFromFile, CommandIDs::showPluginManager, CommandIDs::checkPluginUpdates, CommandIDs::toggleInspector,
            CommandIDs::toggleEditor, CommandIDs::toggleMixer, CommandIDs::toggleAutomation,
            CommandIDs::toggleArranger, CommandIDs::toggleSpectrum, CommandIDs::toggleNotes
        };

        c.addArray (ids, juce::numElementsInArray (ids));
    }

    void MainComponent::getCommandInfo (juce::CommandID id, juce::ApplicationCommandInfo& info)
    {
        auto* s = getSession();
        const bool hasSession = s != nullptr;
        auto* sm = hasSession ? &s->getSelectionManager() : nullptr;
        auto* vs = hasSession ? &s->getViewState() : nullptr;
        // Worked out only for the commands that ask (this runs for every command, often).
        struct Lazy
        {
            std::function<bool()> compute;
            mutable std::optional<bool> value;
            operator bool() const     { if (! value) value = compute(); return *value; }
        };

        const Lazy hasClips { [sm] { return sm != nullptr && ! ClipOps::getSelectedClips (*sm).isEmpty(); } };
        const Lazy hasTrack { [this] { return arrangeView != nullptr && arrangeView->getFirstSelectedTrack() != nullptr; } };
        const Lazy hasTakes { [sm]
        {
            if (sm != nullptr)
                for (auto c : ClipOps::getSelectedClips (*sm))
                    if (CompOps::hasTakes (*c))
                        return true;

            return false;
        } };
        const bool hasRange = vs != nullptr && vs->hasRange();

        using KP = juce::KeyPress;
        const auto ctrl = juce::ModifierKeys::commandModifier;
        const auto shift = juce::ModifierKeys::shiftModifier;
        const auto alt = juce::ModifierKeys::altModifier;

        auto set = [&] (const char* name, const char* desc, const char* cat, bool active = true)
        {
            info.setInfo (name, desc, cat, 0);
            info.setActive (active);
        };

        switch (id)
        {
            // File
            case CommandIDs::newProject:          set ("New Project...", "Create a new project", CommandCategories::file); info.addDefaultKeypress ('n', ctrl); break;
            case CommandIDs::openProject:         set ("Open Project...", "Open a project", CommandCategories::file); info.addDefaultKeypress ('o', ctrl); break;
            case CommandIDs::saveProject:         set ("Save", "Save the project", CommandCategories::file, hasSession); info.addDefaultKeypress ('s', ctrl); break;
            case CommandIDs::saveProjectAs:       set ("Save As...", "Save under a new name", CommandCategories::file, hasSession); info.addDefaultKeypress ('s', ctrl | shift); break;
            case CommandIDs::saveNewVersion:      set ("Save New Version...", "Save as the next numbered version (Song_02, Song_03 ...) beside this one, with a note on what changed", CommandCategories::file, hasSession); info.addDefaultKeypress ('s', ctrl | alt); break;
            case CommandIDs::saveAsTemplate:      set ("Save as Template...", "Save this project's tracks, routing and plugins (without clips) as a template for new projects", CommandCategories::file, hasSession); break;
            case CommandIDs::revealProjectFolder: set ("Show Project Folder", "Open the project folder in Explorer", CommandCategories::file, hasSession); break;
            case CommandIDs::showAudioSettings:   set ("Audio Settings...", "Audio device, sample rate and channels", CommandCategories::audio); break;
            case CommandIDs::reconnectAudioDevice: set ("Reconnect Audio Device", "Open the chosen audio interface again (e.g. after another program released it)", CommandCategories::audio); break;
            case CommandIDs::showPreferences:     set ("Preferences...", "Audio, MIDI, recording, plugins and shortcuts", CommandCategories::file); info.addDefaultKeypress (',', ctrl); break;
            case CommandIDs::importAudio:         set ("Import Audio...", "Import audio files at the playhead", CommandCategories::file, hasSession); info.addDefaultKeypress ('i', ctrl); break;
            case CommandIDs::importMidi:          set ("Import MIDI File...", "Import a MIDI file at the playhead", CommandCategories::file, hasSession); info.addDefaultKeypress ('i', ctrl | shift); break;
            case CommandIDs::exportMixdown:       set ("Export Mixdown...", "Render the mix to an audio file", CommandCategories::file, hasSession); info.addDefaultKeypress ('e', ctrl | shift); break;
            case CommandIDs::exportStems:         set ("Export Stems...", "Render each track to its own file", CommandCategories::file, hasSession); break;
            case CommandIDs::locateMissingFiles:  set ("Locate Missing Files...", "Find audio files this project can't find, or point CDAW at them", CommandCategories::file, hasSession); break;
            case CommandIDs::importDawProject:    set ("Import DAWproject...", "Open a .dawproject (Cubase, Bitwig, Studio One...) as a new CDAW project", CommandCategories::file, true); break;
            case CommandIDs::importCubaseProject: set ("Import Cubase Project...", "Open a Cubase / Nuendo project (.cpr) as a new CDAW project", CommandCategories::file, true); break;
            case CommandIDs::exportDawProject:    set ("Export DAWproject...", "Save this project as a .dawproject for other DAWs", CommandCategories::file, hasSession); break;
            case CommandIDs::exportMidi:          set ("Export MIDI File...", "Write selected (or all) MIDI clips to a .mid file", CommandCategories::file, hasSession); break;
            case juce::StandardApplicationCommandIDs::quit:
                set ("Exit", "Quit CDAW", CommandCategories::file);
                info.addDefaultKeypress (KP::F4Key, alt);
                break;

            // Edit
            case CommandIDs::undo:
                set ("Undo", "Undo", CommandCategories::edit, hasSession && s->getEdit().getUndoManager().canUndo());
                info.addDefaultKeypress ('z', ctrl);
                break;
            case CommandIDs::redo:
                set ("Redo", "Redo", CommandCategories::edit, hasSession && s->getEdit().getUndoManager().canRedo());
                info.addDefaultKeypress ('z', ctrl | shift);
                info.addDefaultKeypress ('y', ctrl);
                break;
            case CommandIDs::deleteSelection:
                set ("Delete", "Delete selected clips, or the selected range", CommandCategories::edit, hasClips || hasRange);
                info.addDefaultKeypress (KP::deleteKey, 0);
                info.addDefaultKeypress (KP::backspaceKey, 0);
                break;
            case CommandIDs::duplicate:           set ("Duplicate", "Duplicate selected clips", CommandCategories::edit, hasClips); info.addDefaultKeypress ('d', ctrl); break;
            case CommandIDs::selectAll:           set ("Select All", "Select all clips", CommandCategories::edit, hasSession); info.addDefaultKeypress ('a', ctrl); break;
            case CommandIDs::deselectAll:         set ("Deselect All", "Clear the selection", CommandCategories::edit, hasSession); info.addDefaultKeypress (KP::escapeKey, 0); break;
            case CommandIDs::splitAtCursor:       set ("Split at Playhead", "Split clips at the playhead", CommandCategories::edit, hasSession); info.addDefaultKeypress ('x', alt); break;
            case CommandIDs::muteClips:           set ("Mute / Unmute Clips", "Toggle mute on selected clips", CommandCategories::edit, hasClips); info.addDefaultKeypress ('m', shift); break;
            case CommandIDs::deleteRangeCloseGap: set ("Delete Range and Close Gap", "Remove the selected range on selected tracks and pull later material back", CommandCategories::edit, hasRange); info.addDefaultKeypress (KP::deleteKey, ctrl | shift); break;
            case CommandIDs::nudgeLeft:           set ("Nudge Left", "Move selected clips left by one grid step", CommandCategories::edit, hasClips); info.addDefaultKeypress (KP::leftKey, ctrl); break;
            case CommandIDs::nudgeRight:          set ("Nudge Right", "Move selected clips right by one grid step", CommandCategories::edit, hasClips); info.addDefaultKeypress (KP::rightKey, ctrl); break;
            case CommandIDs::toggleSnap:
                set ("Snap to Grid", "Toggle snapping", CommandCategories::edit, hasSession);
                info.setTicked (vs != nullptr && vs->snapEnabled.get());
                info.addDefaultKeypress ('j', 0);
                break;
            case CommandIDs::gridFiner:           set ("Finer Grid", "Smaller grid step", CommandCategories::edit, hasSession); info.addDefaultKeypress (']', 0); break;
            case CommandIDs::gridCoarser:         set ("Coarser Grid", "Larger grid step", CommandCategories::edit, hasSession); info.addDefaultKeypress ('[', 0); break;
            case CommandIDs::crossfadeClips:      set ("Crossfade", "Crossfade the selected audio clip(s) with the clips they touch", CommandCategories::edit, hasClips); info.addDefaultKeypress ('x', shift); break;
            case CommandIDs::toggleClipLoop:      set ("Loop Clip", "Loop the selected MIDI clips so extending them repeats the content", CommandCategories::edit, hasClips); info.addDefaultKeypress ('l', shift); break;
            case CommandIDs::resetClipGain:       set ("Reset Clip Gain", "Set the gain of the selected audio clips back to 0 dB", CommandCategories::edit, hasClips); break;
            case CommandIDs::addSection:          set ("Add Song Section", "Add a section (Intro, Verse, Chorus ...) at the playhead or over the loop range", CommandCategories::edit, hasSession); break;

            // Transport
            case CommandIDs::playStop:            set ("Play / Stop", "Start or stop playback", CommandCategories::transport, hasSession); info.addDefaultKeypress (KP::spaceKey, 0); break;
            case CommandIDs::stop:                set ("Stop", "Stop (press again to return to start)", CommandCategories::transport, hasSession); info.addDefaultKeypress (KP::numberPad0, 0); addLinuxNumpadKey (info, '0'); break;
            case CommandIDs::record:
                set ("Record", "Start / stop recording on armed tracks", CommandCategories::transport, hasSession);
                info.addDefaultKeypress (KP::numberPadMultiply, 0);
                addLinuxNumpadKey (info, '*');
                info.addDefaultKeypress ('r', ctrl);
                break;
            case CommandIDs::abortRecording:      set ("Abort Recording", "Stop recording and discard what was recorded", CommandCategories::transport, hasSession && s->getTransport().isRecording()); info.addDefaultKeypress ('r', ctrl | shift); break;
            case CommandIDs::returnToStart:       set ("Return to Start", "Move the playhead to the start", CommandCategories::transport, hasSession); info.addDefaultKeypress (KP::homeKey, 0); break;
            case CommandIDs::gotoEnd:             set ("Go to End", "Move the playhead to the end", CommandCategories::transport, hasSession); info.addDefaultKeypress (KP::endKey, 0); break;
            case CommandIDs::toggleLoop:
                set ("Loop", "Toggle loop (cycle) playback", CommandCategories::transport, hasSession);
                info.setTicked (hasSession && s->getTransport().looping.get());
                info.addDefaultKeypress (KP::numberPadDivide, 0);
                addLinuxNumpadKey (info, '/');
                info.addDefaultKeypress ('l', 0);
                break;
            case CommandIDs::togglePunch:
                set ("Punch In/Out", "Record only inside the loop range", CommandCategories::transport, hasSession);
                info.setTicked (hasSession && s->getEdit().recordingPunchInOut.get());
                info.addDefaultKeypress ('p', 0);
                break;
            case CommandIDs::toggleClick:
                set ("Metronome", "Toggle the click", CommandCategories::transport, hasSession);
                info.setTicked (hasSession && s->getEdit().clickTrackEnabled.get());
                info.addDefaultKeypress ('c', 0);
                break;
            case CommandIDs::toggleCountIn:
                set ("Count-in", "One bar count-in before recording", CommandCategories::transport, hasSession);
                info.setTicked (hasSession && s->getEdit().getCountInMode() != te::Edit::CountIn::none);
                break;
            case CommandIDs::toggleFollowPlayhead:
                set ("Follow Playhead", "Scroll the view during playback", CommandCategories::transport, hasSession);
                info.setTicked (vs != nullptr && vs->followPlayhead.get());
                info.addDefaultKeypress ('f', 0);
                break;
            case CommandIDs::metronomeSettings:
                set ("Metronome Settings...", "Click volume, sound and output", CommandCategories::transport, hasSession);
                break;
            case CommandIDs::toggleReturnOnStop:
                set ("Return to Start Position on Stop", "When stopping, move the cursor back to where playback or recording started", CommandCategories::transport, hasSession);
                info.setTicked (AppContext::get().settings.getBool (SettingKeys::returnOnStop, true));
                break;
            case CommandIDs::addMarker:           set ("Add Marker", "Add a marker at the playhead", CommandCategories::transport, hasSession); info.addDefaultKeypress ('m', ctrl); break;
            case CommandIDs::nextMarker:          set ("Next Marker", "Jump to the next marker", CommandCategories::transport, hasSession); info.addDefaultKeypress (KP::rightKey, alt); break;
            case CommandIDs::prevMarker:          set ("Previous Marker", "Jump to the previous marker", CommandCategories::transport, hasSession); info.addDefaultKeypress (KP::leftKey, alt); break;
            case CommandIDs::setLoopToSelection:  set ("Set Loop to Selection", "Loop the selected range or clips", CommandCategories::transport, hasClips || hasRange); info.addDefaultKeypress ('p', shift); break;

            // View
            case CommandIDs::zoomIn:              set ("Zoom In", "Zoom in horizontally", CommandCategories::view, hasSession); info.addDefaultKeypress ('h', 0); break;
            case CommandIDs::zoomOut:             set ("Zoom Out", "Zoom out horizontally", CommandCategories::view, hasSession); info.addDefaultKeypress ('g', 0); break;
            case CommandIDs::zoomToFit:           set ("Zoom to Fit", "Show the whole project", CommandCategories::view, hasSession); info.addDefaultKeypress ('f', shift); break;
            case CommandIDs::zoomInVertical:      set ("Taller Tracks", "Increase track heights", CommandCategories::view, hasSession); info.addDefaultKeypress ('h', shift); break;
            case CommandIDs::zoomOutVertical:     set ("Shorter Tracks", "Decrease track heights", CommandCategories::view, hasSession); info.addDefaultKeypress ('g', shift); break;

            // Track
            case CommandIDs::addAudioTrack:       set ("Add Audio Track (Mono)", "Add an audio track that records one input channel", CommandCategories::track, hasSession); info.addDefaultKeypress ('t', ctrl); break;
            case CommandIDs::addStereoAudioTrack: set ("Add Audio Track (Stereo)", "Add an audio track that records an input pair", CommandCategories::track, hasSession); break;
            case CommandIDs::addInstrumentTrack:  set ("Add Instrument Track...", "Add a track with an instrument plugin", CommandCategories::track, hasSession); info.addDefaultKeypress ('t', ctrl | shift); break;
            case CommandIDs::addFxTrack:          set ("Add FX Track", "Add an effect return channel fed by sends", CommandCategories::track, hasSession); break;
            case CommandIDs::addGroupTrack:       set ("Add Group Track", "Add a group (submix) track", CommandCategories::track, hasSession); break;
            case CommandIDs::addFolderTrack:      set ("Add Folder Track", "Add a folder to organise tracks", CommandCategories::track, hasSession); break;
            case CommandIDs::deleteTrack:         set ("Delete Track", "Delete the selected tracks", CommandCategories::track, hasTrack); info.addDefaultKeypress (KP::deleteKey, shift); break;
            case CommandIDs::duplicateTrack:      set ("Duplicate Track", "Duplicate the selected track", CommandCategories::track, hasTrack); info.addDefaultKeypress ('d', ctrl | shift); break;
            case CommandIDs::moveTrackUp:         set ("Move Track Up", "Move the selected track up", CommandCategories::track, hasTrack); info.addDefaultKeypress (KP::upKey, ctrl | alt); break;
            case CommandIDs::moveTrackDown:       set ("Move Track Down", "Move the selected track down", CommandCategories::track, hasTrack); info.addDefaultKeypress (KP::downKey, ctrl | alt); break;
            case CommandIDs::toggleArm:           set ("Record Enable Track", "Toggle record enable on selected tracks", CommandCategories::track, hasTrack); info.addDefaultKeypress ('r', 0); break;
            case CommandIDs::toggleMute:          set ("Mute Track", "Toggle mute on selected tracks", CommandCategories::track, hasTrack); info.addDefaultKeypress ('m', 0); break;
            case CommandIDs::toggleSolo:          set ("Solo Track", "Toggle solo on selected tracks", CommandCategories::track, hasTrack); info.addDefaultKeypress ('s', 0); break;
            case CommandIDs::toggleGroupEdit:
            {
                auto* track = hasTrack ? arrangeView->getFirstSelectedTrack() : nullptr;
                auto* folder = track != nullptr ? GroupEdit::findNearestFolder (*track) : nullptr;
                set ("Group Editing", "Edit the tracks in the selected track's folder as one", CommandCategories::track, folder != nullptr);
                info.setTicked (folder != nullptr && GroupEdit::isEnabled (*folder));
                info.addDefaultKeypress ('g', ctrl);
                break;
            }
            case CommandIDs::groupSelectedTracks: set ("Group Selected Tracks", "Put the selected tracks in a new folder with group editing on", CommandCategories::track, hasTrack); info.addDefaultKeypress ('g', ctrl | shift); break;

            // Takes
            case CommandIDs::nextTake:            set ("Next Take", "Play the next take in the selected clips", CommandCategories::takes, hasTakes); info.addDefaultKeypress (KP::downKey, ctrl); break;
            case CommandIDs::prevTake:            set ("Previous Take", "Play the previous take in the selected clips", CommandCategories::takes, hasTakes); info.addDefaultKeypress (KP::upKey, ctrl); break;
            case CommandIDs::toggleTakeLanes:
                set ("Show / Hide Take Lanes", "Toggle the take lanes of the selected tracks", CommandCategories::takes, hasTrack);
                info.addDefaultKeypress ('t', 0);
                break;
            case CommandIDs::unpackTakes:         set ("Unpack Takes to New Tracks", "One new track per take of the selected clips", CommandCategories::takes, hasTakes); break;
            case CommandIDs::deleteUnusedTakes:   set ("Delete Unused Takes", "Forget the takes the selected comps aren't playing (audio files stay on disk)", CommandCategories::takes, hasTakes); break;
            case CommandIDs::flattenTakes:        set ("Flatten Takes", "Keep what plays and forget the take lists of the selected comps (audio files stay on disk)", CommandCategories::takes, hasTakes); break;

            // Tools
            case CommandIDs::toolSelect: set ("Select Tool", "Select and move", CommandCategories::tools, hasSession); info.addDefaultKeypress ('1', 0); info.setTicked (vs && vs->getTool() == Tool::select); break;
            case CommandIDs::toolRange:  set ("Range Tool", "Select a time range", CommandCategories::tools, hasSession); info.addDefaultKeypress ('2', 0); info.setTicked (vs && vs->getTool() == Tool::range); break;
            case CommandIDs::toolSplit:  set ("Split Tool", "Click to split clips", CommandCategories::tools, hasSession); info.addDefaultKeypress ('3', 0); info.setTicked (vs && vs->getTool() == Tool::split); break;
            case CommandIDs::toolDraw:   set ("Draw Tool", "Draw MIDI clips", CommandCategories::tools, hasSession); info.addDefaultKeypress ('4', 0); info.setTicked (vs && vs->getTool() == Tool::draw); break;
            case CommandIDs::toolErase:  set ("Erase Tool", "Click to delete clips", CommandCategories::tools, hasSession); info.addDefaultKeypress ('5', 0); info.setTicked (vs && vs->getTool() == Tool::erase); break;
            case CommandIDs::toolMute:   set ("Mute Tool", "Click to mute clips", CommandCategories::tools, hasSession); info.addDefaultKeypress ('6', 0); info.setTicked (vs && vs->getTool() == Tool::mute); break;

            case CommandIDs::toggleEditor:
                set ("MIDI Editor", "Show / hide the MIDI editor", CommandCategories::view, hasSession);
                info.setTicked (showLowerZone && lowerZone != nullptr && lowerZone->getPage() == LowerZone::Page::editor);
                info.addDefaultKeypress ('e', ctrl);
                break;
            case CommandIDs::toggleMixer:
                set ("Mixer", "Show / hide the mixer", CommandCategories::view, hasSession);
                info.setTicked (showLowerZone && lowerZone != nullptr && lowerZone->getPage() == LowerZone::Page::mixer);
                info.addDefaultKeypress (KP::F3Key, 0);
                break;
            case CommandIDs::toggleNotes:
                set ("Notes and Lyrics", "Show / hide the song's notes and the lyrics of each section", CommandCategories::view, hasSession);
                info.setTicked (showLowerZone && lowerZone != nullptr && lowerZone->getPage() == LowerZone::Page::notes);
                info.addDefaultKeypress (KP::F4Key, 0);
                break;
            case CommandIDs::toggleAutomation:
                set ("Show / Hide Automation", "Toggle automation lanes on the selected tracks", CommandCategories::view, hasTrack);
                info.addDefaultKeypress ('a', 0);
                break;
            case CommandIDs::toggleArranger:
                set ("Arranger Track", "Show / hide the song-section strip under the ruler", CommandCategories::view, hasSession);
                info.setTicked (arrangeView != nullptr && arrangeView->isArrangerShown());
                break;
            case CommandIDs::toggleSpectrum:
                set ("Spectrum Analyser", "Show / hide the master output spectrum next to the mixer's master strip", CommandCategories::view, hasSession);
                info.setTicked (vs != nullptr && (bool) vs->state.getProperty (ViewIDs::showSpectrum, false));
                break;
            case CommandIDs::toggleInspector:
                set ("Inspector", "Show / hide the track inspector", CommandCategories::view, hasSession);
                info.setTicked (showInspector);
                info.addDefaultKeypress ('i', alt);
                break;

            // Plugins
            case CommandIDs::showPluginManager: set ("Plugin Manager...", "Scan for plugins and manage the plugin list", CommandCategories::plugins); break;
            case CommandIDs::openPluginFromFile: set ("Open Plugin From File...", "Load a VST3 directly onto the selected track", CommandCategories::plugins, hasSession); break;
            case CommandIDs::checkPluginUpdates: set ("Check for Plugin Updates...", "See whether cdaw-plugins has changes this CDAW doesn't have yet, and update to them", CommandCategories::plugins); break;

            default: break;
        }
    }

    void MainComponent::startPlayback (bool record)
    {
        auto* s = getSession();
        if (s == nullptr)
            return;

        auto& transport = s->getTransport();
        playStartPosition = transport.getPosition();

        if (record)
        {
            // The track's old take stays quiet under a new one, except for the lead-in to a punch.
            CDAWEngineBehaviour::muteOldTakesWhilstRecording = ! s->getEdit().recordingPunchInOut.get();
            transport.record (false, false);

            if (! transport.isRecording())
                statusBar->showMessage ("Nothing to record: record-enable a track with an input first (R).");
        }
        else
        {
            transport.play (false);
        }
    }

    void MainComponent::stopPlayback (bool discard)
    {
        auto* s = getSession();
        if (s == nullptr)
            return;

        auto& transport = s->getTransport();
        transport.stop (discard, false);

        if (AppContext::get().settings.getBool (SettingKeys::returnOnStop, true))
        {
            transport.setPosition (playStartPosition);

            if (arrangeView != nullptr)
                arrangeView->scrollToTime (playStartPosition);
        }
    }

    void MainComponent::deleteSelection()
    {
        auto* s = getSession();
        if (s == nullptr)
            return;

        auto& edit = s->getEdit();
        auto& sm = s->getSelectionManager();
        auto clips = ClipOps::getSelectedClips (sm);

        if (! clips.isEmpty())
        {
            edit.getUndoManager().beginNewTransaction ("Delete clips");
            sm.deselectAll();

            // A recording made over older material: deleting it brings that material back.
            juce::ReferenceCountedArray<te::Clip> held;
            for (auto c : clips)
                held.add (c);

            juce::Array<te::Clip*> plain;

            for (auto c : held)
                if (c->state.getParent().isValid() && ! CompOps::discardRecording (*c, s->getRecordedFirstRow (*c)))
                    plain.add (c);

            // Putting the old material back can have merged or removed some of the others.
            plain.removeIf ([] (te::Clip* c) { return ! c->state.getParent().isValid(); });
            ClipOps::deleteClips (plain);
        }
        else if (s->getViewState().hasRange())
        {
            edit.getUndoManager().beginNewTransaction ("Delete range");
            te::deleteRegionOfTracks (edit, s->getViewState().getRange(), true, te::CloseGap::no, &sm);
        }
    }

    bool MainComponent::perform (const InvocationInfo& info)
    {
        auto& ctx = AppContext::get();
        auto* s = getSession();

        // Commands that don't need a project
        switch (info.commandID)
        {
            case CommandIDs::newProject:        newProjectDialog(); return true;
            case CommandIDs::openProject:       openProjectDialog(); return true;
            case CommandIDs::showAudioSettings: PreferencesDialog::show (0); return true;
            case CommandIDs::reconnectAudioDevice:
                if (ctx.deviceMonitor != nullptr)
                    ctx.deviceMonitor->reconnect();
                return true;
            case CommandIDs::showPreferences:   PreferencesDialog::show (0); return true;
            case CommandIDs::showPluginManager: PluginMenus::showPluginManager (ctx.engine()); return true;
            case CommandIDs::checkPluginUpdates: checkForPluginUpdates(); return true;
            case juce::StandardApplicationCommandIDs::quit:
                juce::JUCEApplication::getInstance()->systemRequestedQuit();
                return true;
            default: break;
        }

        if (s == nullptr)
            return false;

        auto& edit = s->getEdit();
        auto& transport = s->getTransport();
        auto& sm = s->getSelectionManager();
        auto& vs = s->getViewState();
        auto& um = edit.getUndoManager();

        auto selectedTracks = [&sm]
        {
            juce::Array<te::Track*> tracks;
            for (auto obj : sm.getSelectedObjects())
                if (auto t = dynamic_cast<te::Track*> (obj))
                    tracks.add (t);
            return tracks;
        };

        auto insertAfter = [this]() -> te::Track* { return arrangeView != nullptr ? arrangeView->getFirstSelectedTrack() : nullptr; };

        switch (info.commandID)
        {
            case CommandIDs::saveProject:         saveProject(); return true;
            case CommandIDs::saveProjectAs:       saveProjectAsDialog(); return true;
            case CommandIDs::saveNewVersion:      saveNewVersionDialog(); return true;
            case CommandIDs::saveAsTemplate:      saveAsTemplateDialog(); return true;
            case CommandIDs::revealProjectFolder: s->getEditFile().revealToUser(); return true;
            case CommandIDs::importAudio:         importAudioDialog(); return true;
            case CommandIDs::importMidi:          importMidiDialog(); return true;
            case CommandIDs::exportMixdown:       transport.stop (false, false); ExportDialog::show (*s, false); return true;
            case CommandIDs::exportStems:         transport.stop (false, false); ExportDialog::show (*s, true); return true;
            case CommandIDs::exportMidi:          exportMidiDialog(); return true;
            case CommandIDs::locateMissingFiles:  MissingFilesDialog::show (*s, true); return true;
            case CommandIDs::importDawProject:    importDawProjectDialog(); return true;
            case CommandIDs::importCubaseProject: importCubaseProjectDialog(); return true;
            case CommandIDs::exportDawProject:    exportDawProjectDialog(); return true;

            case CommandIDs::undo:                edit.undo(); return true;
            case CommandIDs::redo:                edit.redo(); return true;
            case CommandIDs::deleteSelection:     deleteSelection(); return true;

            case CommandIDs::duplicate:
            {
                um.beginNewTransaction ("Duplicate");
                auto copies = ClipOps::duplicateClips (edit, ClipOps::getSelectedClips (sm));
                sm.deselectAll();
                for (auto c : copies)
                    sm.addToSelection (c);
                return true;
            }

            case CommandIDs::selectAll:
                sm.deselectAll();
                for (auto ct : te::getClipTracks (edit))
                    for (auto c : ct->getClips())
                        sm.addToSelection (c);
                return true;

            case CommandIDs::deselectAll:
                sm.deselectAll();
                vs.clearRange();
                return true;

            case CommandIDs::splitAtCursor:
                ClipOps::splitAt (edit, sm, transport.getPosition());
                return true;

            case CommandIDs::muteClips:
            {
                auto clips = ClipOps::getSelectedClips (sm);
                const bool allMuted = std::all_of (clips.begin(), clips.end(), [] (te::Clip* c) { return c->isMuted(); });
                um.beginNewTransaction ("Mute clips");
                ClipOps::setMuted (clips, ! allMuted);
                return true;
            }

            case CommandIDs::deleteRangeCloseGap:
                um.beginNewTransaction ("Delete range and close gap");
                te::deleteRegionOfTracks (edit, vs.getRange(), true, te::CloseGap::yes, &sm);
                vs.clearRange();
                return true;

            case CommandIDs::nudgeLeft:
            case CommandIDs::nudgeRight:
            {
                auto clips = ClipOps::getSelectedClips (sm);
                if (clips.isEmpty())
                    return true;

                auto step = vs.getGridDuration (clips.getFirst()->getPosition().getStart());
                um.beginNewTransaction ("Nudge");
                ClipOps::moveClips (edit, clips, info.commandID == CommandIDs::nudgeLeft ? te::TimeDuration() - step : step, 0, false);
                return true;
            }

            case CommandIDs::toggleSnap:   vs.snapEnabled = ! vs.snapEnabled.get(); return true;

            case CommandIDs::crossfadeClips:
            {
                um.beginNewTransaction ("Crossfade");
                auto made = ClipOps::crossfadeClips (ClipOps::getSelectedClips (sm), te::TimeDuration::fromSeconds (ClipOps::defaultCrossfadeSeconds));
                statusBar->showMessage (made > 0 ? "Crossfaded " + juce::String (made) + " join(s) - drag the fade handles to lengthen"
                                                 : juce::String ("Select audio clips that touch each other to crossfade them"));
                return true;
            }

            case CommandIDs::toggleClipLoop:
            {
                auto clips = ClipOps::getSelectedClips (sm);
                const bool allLooping = std::all_of (clips.begin(), clips.end(), [] (te::Clip* c) { return c->isLooping(); });
                um.beginNewTransaction ("Loop clip");
                for (auto c : clips)
                    if (ClipOps::canToggleLoop (*c))
                        ClipOps::setLooping (*c, ! allLooping);
                return true;
            }

            case CommandIDs::resetClipGain:
                um.beginNewTransaction ("Reset clip gain");
                for (auto c : ClipOps::getSelectedClips (sm))
                    if (auto ac = dynamic_cast<te::AudioClipBase*> (c))
                        ac->setGainDB (0.0f);
                return true;

            case CommandIDs::addSection:
                if (arrangeView != nullptr)
                {
                    if (! arrangeView->isArrangerShown())
                        arrangeView->setArrangerShown (true);
                    arrangeView->addSectionAtPlayhead();
                }
                return true;
            case CommandIDs::gridFiner:
            case CommandIDs::gridCoarser:
            {
                // Step through the straight divisions Bar .. 1/32 (index 0..5), starting from what's showing now.
                auto current = vs.isAdaptiveGrid() ? EditViewState::findGridIndex (vs.getGrid().name) : vs.gridIndex.get();
                current = juce::jlimit (0, 5, current);
                vs.gridIndex = juce::jlimit (0, 5, current + (info.commandID == CommandIDs::gridFiner ? 1 : -1));
                return true;
            }

            // Transport
            case CommandIDs::playStop:
                if (transport.isPlaying() || transport.isRecording())  stopPlayback (false);
                else                                                   startPlayback (false);
                return true;

            case CommandIDs::stop:
                if (transport.isPlaying() || transport.isRecording())  stopPlayback (false);
                else                                                   transport.setPosition (te::TimePosition());
                return true;

            case CommandIDs::record:
                if (transport.isRecording())
                    stopPlayback (false);
                else
                    startPlayback (true);
                return true;

            case CommandIDs::abortRecording:
                stopPlayback (true);
                statusBar->showMessage ("Recording discarded");
                return true;

            case CommandIDs::metronomeSettings:
                if (transportBar != nullptr)
                    MetronomePanel::show (edit, *transportBar);
                return true;

            case CommandIDs::toggleReturnOnStop:
                ctx.settings.setBool (SettingKeys::returnOnStop, ! ctx.settings.getBool (SettingKeys::returnOnStop, true));
                return true;

            case CommandIDs::returnToStart:  transport.setPosition (te::TimePosition()); if (arrangeView) arrangeView->scrollToTime ({}); return true;
            case CommandIDs::gotoEnd:        transport.setPosition (te::TimePosition() + edit.getLength()); if (arrangeView) arrangeView->scrollToTime (te::TimePosition() + edit.getLength()); return true;
            case CommandIDs::addMarker:
                um.beginNewTransaction ("Add marker");
                TempoOps::addMarker (edit, transport.getPosition());
                return true;
            case CommandIDs::nextMarker:
            case CommandIDs::prevMarker:
            {
                auto t = TempoOps::getNextMarkerTime (edit, transport.getPosition(), info.commandID == CommandIDs::nextMarker);
                transport.setPosition (t);
                if (arrangeView) arrangeView->scrollToTime (t);
                return true;
            }
            case CommandIDs::toggleLoop:     transport.looping = ! transport.looping.get(); return true;
            case CommandIDs::togglePunch:    edit.recordingPunchInOut = ! edit.recordingPunchInOut.get(); return true;
            case CommandIDs::toggleClick:    edit.clickTrackEnabled = ! edit.clickTrackEnabled.get(); return true;
            case CommandIDs::toggleCountIn:
                edit.setCountInMode (edit.getCountInMode() != te::Edit::CountIn::none ? te::Edit::CountIn::none
                                     : ctx.settings.getInt (SettingKeys::countInBars, 1) == 2 ? te::Edit::CountIn::twoBar
                                                                                              : te::Edit::CountIn::oneBar);
                return true;
            case CommandIDs::toggleFollowPlayhead: vs.followPlayhead = ! vs.followPlayhead.get(); return true;

            case CommandIDs::setLoopToSelection:
            {
                auto range = vs.getRange();

                if (range.isEmpty())
                {
                    te::SelectableList clips;
                    for (auto c : ClipOps::getSelectedClips (sm))
                        clips.add (c);
                    range = te::getTimeRangeForSelectedItems (clips);
                }

                if (! range.isEmpty())
                {
                    transport.setLoopRange (range);
                    transport.looping = true;
                }
                return true;
            }

            // View
            case CommandIDs::zoomIn:          if (arrangeView) arrangeView->zoomBy (1.4); return true;
            case CommandIDs::zoomOut:         if (arrangeView) arrangeView->zoomBy (1.0 / 1.4); return true;
            case CommandIDs::zoomToFit:       if (arrangeView) arrangeView->zoomToFit(); return true;
            case CommandIDs::zoomInVertical:  if (arrangeView) arrangeView->zoomTrackHeights (1.25); return true;
            case CommandIDs::zoomOutVertical: if (arrangeView) arrangeView->zoomTrackHeights (0.8); return true;

            // Track
            case CommandIDs::addAudioTrack:
                um.beginNewTransaction ("Add audio track");
                TrackOps::addAudioTrack (edit, &sm, insertAfter());
                return true;
            case CommandIDs::addStereoAudioTrack:
                um.beginNewTransaction ("Add audio track");
                TrackOps::addAudioTrack (edit, &sm, insertAfter(), {}, ChannelMode::stereo);
                return true;
            case CommandIDs::addInstrumentTrack:
                addInstrumentTrackMenu();
                return true;
            case CommandIDs::addFxTrack:
                um.beginNewTransaction ("Add FX track");
                TrackOps::addFxTrack (edit, &sm, insertAfter());
                return true;
            case CommandIDs::addGroupTrack:
                um.beginNewTransaction ("Add group track");
                TrackOps::addFolderTrack (edit, &sm, true, insertAfter());
                return true;
            case CommandIDs::addFolderTrack:
                um.beginNewTransaction ("Add folder track");
                TrackOps::addFolderTrack (edit, &sm, false, insertAfter());
                return true;
            case CommandIDs::deleteTrack:
            {
                auto tracks = selectedTracks();
                um.beginNewTransaction ("Delete track");
                sm.deselectAll();
                TrackOps::deleteTracks (edit, tracks);
                return true;
            }
            case CommandIDs::duplicateTrack:
                if (auto t = insertAfter())
                {
                    um.beginNewTransaction ("Duplicate track");
                    TrackOps::duplicateTrack (edit, *t);
                }
                return true;
            case CommandIDs::moveTrackUp:
            case CommandIDs::moveTrackDown:
                if (auto t = insertAfter())
                {
                    um.beginNewTransaction ("Move track");
                    TrackOps::moveTrack (edit, *t, info.commandID == CommandIDs::moveTrackUp ? -1 : 1);
                }
                return true;
            case CommandIDs::toggleArm:
                for (auto t : selectedTracks())
                    if (auto at = dynamic_cast<te::AudioTrack*> (t))
                        TrackOps::setArmed (*at, ! TrackOps::isArmed (*at));
                return true;
            case CommandIDs::toggleMute:
                um.beginNewTransaction ("Mute");
                for (auto t : selectedTracks())
                    t->setMute (! t->isMuted (false));
                return true;
            case CommandIDs::toggleSolo:
                um.beginNewTransaction ("Solo");
                for (auto t : selectedTracks())
                    t->setSolo (! t->isSolo (false));
                return true;
            case CommandIDs::toggleGroupEdit:
                if (auto* t = insertAfter())
                {
                    if (auto* folder = GroupEdit::findNearestFolder (*t))
                    {
                        const bool on = ! GroupEdit::isEnabled (*folder);
                        GroupEdit::setEnabled (*folder, on);
                        statusBar->showMessage ("Group editing " + juce::String (on ? "on" : "off") + " for " + folder->getName());
                    }
                }
                return true;
            case CommandIDs::groupSelectedTracks:
            {
                auto tracks = selectedTracks();

                // Or the tracks of the selected clips.
                if (tracks.isEmpty())
                    for (auto c : ClipOps::getSelectedClips (sm))
                        tracks.addIfNotAlreadyThere (c->getTrack());

                um.beginNewTransaction ("Group tracks");
                if (auto folder = GroupEdit::groupTracks (edit, &sm, tracks))
                    statusBar->showMessage ("Grouped " + juce::String (folder->getAllSubTracks (true).size()) + " tracks in " + folder->getName() + ", group editing on");
                return true;
            }

            // Takes
            case CommandIDs::nextTake:
            case CommandIDs::prevTake:
            {
                um.beginNewTransaction ("Choose take");
                auto selected = ClipOps::getSelectedClips (sm);
                juce::ReferenceCountedArray<te::Clip> pieces;

                for (auto c : selected)
                    pieces.add (c);

                for (auto c : pieces)
                    if (c->state.getParent().isValid() && CompOps::hasTakes (*c))
                        CompOps::stepTake (*c, info.commandID == CommandIDs::nextTake ? 1 : -1);

                return true;
            }
            case CommandIDs::toggleTakeLanes:
            {
                juce::Array<te::Track*> tracks = selectedTracks();

                if (tracks.isEmpty())
                    if (auto* t = insertAfter())
                        tracks.add (t);

                for (auto* t : tracks)
                    EditViewState::setShowingTakes (*t, ! EditViewState::isShowingTakes (*t));

                return true;
            }
            case CommandIDs::unpackTakes:
            case CommandIDs::deleteUnusedTakes:
            case CommandIDs::flattenTakes:
            {
                juce::ReferenceCountedArray<te::Clip> clips;

                for (auto c : ClipOps::getSelectedClips (sm))
                    if (CompOps::hasTakes (*c))
                        clips.add (c);

                if (info.commandID == CommandIDs::unpackTakes)
                {
                    um.beginNewTransaction ("Unpack takes");

                    // A comp is unpacked once, not once per piece.
                    juce::ReferenceCountedArray<te::Clip> done;

                    for (auto c : clips)
                    {
                        if (! done.contains (c))
                        {
                            CompOps::unpackTakesToTracks (*c);
                            done.addArray (CompOps::getComp (*c));
                        }
                    }

                    return true;
                }

                um.beginNewTransaction (info.commandID == CommandIDs::flattenTakes ? "Flatten takes" : "Delete unused takes");

                for (auto c : clips)
                {
                    if (! c->state.getChildWithName (te::IDs::TAKES).isValid())
                        continue;

                    if (info.commandID == CommandIDs::deleteUnusedTakes)
                    {
                        CompOps::deleteUnusedTakes (*c);
                    }
                    else
                    {
                        for (auto piece : CompOps::getComp (*c))
                            CompOps::removeTakes (*piece);
                    }
                }

                return true;
            }

            // Tools
            case CommandIDs::toolSelect: vs.tool = (int) Tool::select; return true;
            case CommandIDs::toolRange:  vs.tool = (int) Tool::range; return true;
            case CommandIDs::toolSplit:  vs.tool = (int) Tool::split; return true;
            case CommandIDs::toolDraw:   vs.tool = (int) Tool::draw; return true;
            case CommandIDs::toolErase:  vs.tool = (int) Tool::erase; return true;
            case CommandIDs::toolMute:   vs.tool = (int) Tool::mute; return true;

            case CommandIDs::openPluginFromFile: openPluginFromFileDialog(); return true;
            case CommandIDs::toggleAutomation:
                if (arrangeView != nullptr)
                {
                    auto tracks = selectedTracks();
                    if (tracks.isEmpty())
                        if (auto t = arrangeView->getFirstSelectedTrack())
                            tracks.add (t);
                    arrangeView->toggleAutomationLanes (tracks);
                }
                return true;
            case CommandIDs::toggleInspector:    showInspector = ! showInspector; resized(); return true;
            case CommandIDs::toggleArranger:
                if (arrangeView != nullptr)
                    arrangeView->setArrangerShown (! arrangeView->isArrangerShown());
                return true;
            case CommandIDs::toggleSpectrum:
            {
                const bool show = ! (bool) vs.state.getProperty (ViewIDs::showSpectrum, false);
                vs.state.setProperty (ViewIDs::showSpectrum, show, nullptr);

                // The analyser lives beside the mixer's master strip, so bring the mixer up.
                if (show && ! (showLowerZone && lowerZone != nullptr && lowerZone->getPage() == LowerZone::Page::mixer))
                    setLowerZoneVisible (true, (int) LowerZone::Page::mixer);
                return true;
            }
            case CommandIDs::toggleEditor:
            case CommandIDs::toggleMixer:
            case CommandIDs::toggleNotes:
            {
                auto page = info.commandID == CommandIDs::toggleMixer ? LowerZone::Page::mixer
                          : info.commandID == CommandIDs::toggleNotes ? LowerZone::Page::notes
                                                                      : LowerZone::Page::editor;
                const bool isShowingThis = showLowerZone && lowerZone != nullptr && lowerZone->getPage() == page;

                // Ctrl+E with a MIDI clip selected opens that clip.
                if (! isShowingThis && page == LowerZone::Page::editor && lowerZone != nullptr)
                    for (auto c : ClipOps::getSelectedClips (sm))
                        if (auto mc = dynamic_cast<te::MidiClip*> (c)) { lowerZone->editClip (*mc); break; }

                setLowerZoneVisible (! isShowingThis, (int) page);
                return true;
            }

            default:
                return false;
        }
    }
}
