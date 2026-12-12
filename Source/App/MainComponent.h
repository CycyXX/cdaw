#pragma once

#include "../PCH.h"

namespace cdaw
{
    class StatusBar;
    class TransportBar;
    class ClipInfoBar;
    class ArrangeView;
    class ProjectSession;
    class InspectorPanel;
    class LowerZone;
    namespace PluginUpdates { struct Status; }

    /** Root component: menu bar, transport, arrangement, status bar.
        Root ApplicationCommandTarget (commands are implemented in MainCommands.cpp). */
    class MainComponent : public juce::Component,
                          public juce::ApplicationCommandTarget,
                          public juce::MenuBarModel,
                          private juce::ChangeListener,
                          private juce::Timer
    {
    public:
        MainComponent();
        ~MainComponent() override;

        void resized() override;
        void paint (juce::Graphics&) override;

        /** Called after a project is opened/closed so the workspace rebuilds. */
        void sessionChanged();

        /** Asks to save unsaved changes, then calls onDone(true) if it's OK to continue. */
        void confirmDiscardOrSave (std::function<void (bool)> onDone);

        void openProject (const juce::File& editFile, const juce::File& recoverFrom = {});

        /** Told how opening a project is going (0..1) while this window isn't showing, as at
            startup. Once it's showing, openProject shows its own progress window. */
        std::function<void (const juce::String& step, double progress)> onOpenProgressWhileHidden;

        /** Tells the user about audio files and plugins the open project can't find (and offers to
            reconnect them). Call once the window is showing. */
        void checkProjectHealth();

        void openProjectChecked (const juce::File& editFile);   // offers autosave recovery first
        /** Asks for a name and creates the project, from a template if one is given. */
        void newProjectDialog (const juce::File& templateFile = {});
        void openProjectDialog();
        /** Imports a Cubase project (.cpr) as a new CDAW project and opens it, with progress.
            `matchSimilarPlugins`: see CubaseProject::ImportOptions. */
        /** projectName empty = named after the .cpr file. */
        void importCubaseProject (const juce::File& source, bool matchSimilarPlugins, const juce::String& projectName = {});

        // ApplicationCommandTarget
        juce::ApplicationCommandTarget* getNextCommandTarget() override  { return nullptr; }
        void getAllCommands (juce::Array<juce::CommandID>&) override;
        void getCommandInfo (juce::CommandID, juce::ApplicationCommandInfo&) override;
        bool perform (const InvocationInfo&) override;

        // MenuBarModel
        juce::StringArray getMenuBarNames() override;
        juce::PopupMenu getMenuForIndex (int topLevelMenuIndex, const juce::String&) override;
        void menuItemSelected (int, int) override {}

    private:
        juce::MenuBarComponent menuBar { this };
        std::unique_ptr<StatusBar> statusBar;
        std::unique_ptr<TransportBar> transportBar;
        std::unique_ptr<ClipInfoBar> clipInfoBar;
        std::unique_ptr<ArrangeView> arrangeView;
        std::unique_ptr<InspectorPanel> inspector;
        bool showInspector = true;
        te::TimePosition playStartPosition;
        void startPlayback (bool record);
        void stopPlayback (bool discard);
        std::unique_ptr<LowerZone> lowerZone;
        bool showLowerZone = false;
        int lowerZoneHeight = 460;
        void setLowerZoneVisible (bool, int page);
        std::unique_ptr<juce::Component> placeholder;
        juce::TooltipWindow tooltipWindow { this, 600 };

        void changeListenerCallback (juce::ChangeBroadcaster*) override;
        void timerCallback() override;
        void updateTitle();
        void saveProject (std::function<void (bool)> onDone = nullptr);

        void saveProjectAsDialog (std::function<void (bool)> onDone = nullptr);
        void saveNewVersionDialog();
        void saveAsTemplateDialog();
        juce::PopupMenu createVersionsMenu();
        juce::PopupMenu createTemplatesMenu();
        /** Writes text still being typed on the Notes page into the project (before saving). */
        void commitNotes();
        void showSaveFailed (const juce::File&);
        void openPluginFromFileDialog();
        /** Plugins > Check for Plugin Updates: checks in the background, then reports or offers the update. */
        void checkForPluginUpdates();
        void showPluginUpdateStatus (const juce::File& sourceFolder, const PluginUpdates::Status&);
        bool checkingPluginUpdates = false;
        void importAudioDialog();
        void importMidiDialog();
        void exportMidiDialog();
        void importDawProjectDialog();
        void importCubaseProjectDialog();
        void exportDawProjectDialog();
        void addInstrumentTrackMenu();
        void performTrackCommand (int commandID);
        void deleteSelection();

        ProjectSession* getSession() const;

        std::unique_ptr<juce::FileChooser> chooser;
        juce::String lastTitle;
    };
}
