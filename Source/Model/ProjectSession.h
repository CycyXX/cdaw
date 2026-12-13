#pragma once

#include "../PCH.h"
#include "EditViewState.h"
#include "../Engine/MasterAnalyser.h"

namespace cdaw
{
    /** One open project: a folder holding <Name>.cdaw plus Audio/, Bounces/, MIDI/,
        Backups/ and Cache/. Owns the te::Edit and its SelectionManager.

        The .cdaw file is Tracktion's edit XML under CDAW's own extension. Projects saved by
        earlier CDAW builds as <Name>.tracktionedit are converted when opened: the project is
        saved as <Name>.cdaw and the old file is moved into Backups/. */
    class ProjectSession : private juce::Timer,
                           private te::TransportControl::Listener
    {
    public:
        static constexpr const char* projectFileSuffix = ".cdaw";
        static constexpr const char* legacyProjectFileSuffix = ".tracktionedit";

        /** True for .cdaw files and for .tracktionedit files from earlier builds. */
        static bool isProjectFile (const juce::File&);

        /** File-chooser pattern matching both. */
        static juce::String getProjectFilePattern()     { return "*.cdaw;*.tracktionedit"; }

        /** Opens an existing project file, or creates a new project if the file doesn't exist.
            If recoverFrom is given (an autosave), the project is loaded from it instead and marked unsaved.
            alreadyRead is what isReadable just read, to save reading it again. onPluginsLoaded is
            called between loading the plugins and preparing the audio, for showing progress. */
        ProjectSession (te::Engine&, const juce::File& editFile, const juce::File& recoverFrom = {},
                        const juce::ValueTree& alreadyRead = {}, const std::function<void()>& onPluginsLoaded = {});

        /** How many third-party plugins a project's state holds, racks and clips included. */
        static int countExternalPlugins (const juce::ValueTree& projectState);

        /** The autosave sibling (.tmp_<Name>) if it's newer than the project file. */
        static juce::File findNewerAutosave (const juce::File& editFile);

        /** Resolves a relative source path stored in the edit (both Tracktion styles). */
        static juce::File resolveRelativePath (const juce::File& editFile, const juce::String& path);
        void discardAutosave();
        ~ProjectSession();

        bool isValid() const                    { return edit != nullptr; }
        te::Edit& getEdit()                     { return *edit; }
        te::SelectionManager& getSelectionManager() { return selectionManager; }
        te::TransportControl& getTransport()    { return edit->getTransport(); }
        EditViewState& getViewState()           { return *viewState; }
        MasterAnalyser& getAnalyser()           { return *analyser; }

        juce::File getEditFile() const          { return editFile; }
        juce::File getProjectFolder() const     { return editFile.getParentDirectory(); }
        juce::File getAudioFolder() const;
        juce::File getBouncesFolder() const;
        juce::File getMidiFolder() const;
        juce::File getBackupsFolder() const;
        juce::String getName() const            { return editFile.getFileNameWithoutExtension(); }

        /** Audio files that had moved and were found again when the project opened. */
        int getReconnectedFileCount() const     { return reconnectedFiles; }

        bool hasChangedSinceSaved() const       { return edit != nullptr && edit->hasChangedSinceSaved(); }

        /** Stops a recording in progress and keeps the takes. Tracktion only adds recorded clips
            when the transport stops, so call this before asking whether to save (otherwise a
            take made while quitting or opening another project never reaches the file).
            Returns true if it was recording. */
        bool stopRecordingKeepingTakes();

        /** For a clip the last recording produced: the first lane of that recording's takes, if it was
            recorded over older material (see CompOps::absorbRecording); otherwise 0. */
        int getRecordedFirstRow (const te::Clip&) const;

        /** Whether a project file (or the autosave to recover from) can be read, without loading
            its plugins. A file that doesn't exist yet counts as readable (a new project). */
        /** The project file a "Save As" should write for what the user picked in the file dialog.
            An existing project file is overwritten in place (they confirmed that). A new name
            makes a new project folder next to the other projects: if the dialog was inside a
            project's own folder, beside that folder rather than nested in it. */
        static juce::File resolveSaveAsTarget (const juce::File& chosen);

        static bool isReadable (te::Engine&, const juce::File& editFile, const juce::File& recoverFrom = {},
                                juce::ValueTree* stateRead = nullptr);

        /** Saves to the edit file and writes a rotating backup. */
        bool save();

        /** Writes a copy of the project into a new folder (copying audio under the old
            project folder), then continues working in the new location. */
        bool saveAs (const juce::File& newEditFile);

        /** Saves as the next numbered version beside this one (Song -> Song_02 -> Song_03, see
            ProjectVersions) with `note` saying what changed, then continues working in it. The
            version before stays as it was last saved. Returns the new file, or {} on failure. */
        juce::File saveNewVersion (const juce::String& note);

        /** Quick background save to the .tmp_ sibling, used for crash recovery. */
        void autosave();

        /** Creates the folder layout for a new project named <name> inside <parent>. Returns the edit file. */
        static juce::File createProjectFolder (const juce::File& parent, const juce::String& name);

    private:
        te::Engine& engine;
        juce::File editFile;
        int reconnectedFiles = 0;

        std::unique_ptr<te::Edit> edit;
        te::SelectionManager selectionManager { engine };

        // The last recording: its clips are selected when it ends; where it went over older material,
        // the lane its own takes start at (by clip ID), so Delete can bring the old material back.
        std::map<juce::String, int> recordedFirstRow;
        bool selectedRecording = false;
        std::unique_ptr<EditViewState> viewState;
        std::unique_ptr<MasterAnalyser> analyser;

        // Kept for as long as the project stays at this path. Tracktion's file writer lives only as
        // long as something uses it and finishes its work before it goes, so a temporary one holds up
        // the message thread until the autosave is on disk.
        std::unique_ptr<te::EditFileOperations> fileOperations;
        te::EditFileOperations& getFileOperations();

        // Which of Tracktion's two styles each relative path turned out to be (see
        // resolveRelativePath). Painting asks for source files, so this keeps the disk out of it.
        enum class PathStyle { fromFolder, fromFile };
        std::map<juce::String, PathStyle> pathStyles;
        juce::CriticalSection pathStylesLock;
        juce::File resolvePath (const juce::String&);

        void timerCallback() override           { autosave(); }

        // A recording over something already on the track lands as a new take: Tracktion leaves the
        // old clips alone (overlay mode, just for this moment), then CompOps gathers them up.
        void recordingStarted (te::SyncPoint, std::optional<te::TimeRange>) override;
        void recordingAboutToStop (te::InputDeviceInstance&, te::EditItemID) override;
        void recordingFinished (te::InputDeviceInstance&, te::EditItemID, const te::Clip::Array&) override;

        void configureEdit (bool isNew);
        void writeBackup();
        void retireLegacyFile();
        void ensureFolders();
    };
}
