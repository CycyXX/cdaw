#include "MainComponent.h"
#include "AppContext.h"
#include "PluginUpdates.h"
#include "../Commands/CommandIDs.h"
#include "../Engine/AudioDeviceSetup.h"
#include "../Model/ClipOps.h"
#include "../UI/Project/MissingFilesDialog.h"
#include "../Model/CubaseProject.h"
#include "../Model/DawProject.h"
#include "../Model/ProjectSession.h"
#include "../Model/ProjectVersions.h"
#include "../Model/TemplateOps.h"
#include "../Model/TrackOps.h"
#include "../UI/Notes/NotesPage.h"
#include "../UI/Project/TemplateDialogs.h"
#include "../UI/Arrange/ArrangeView.h"
#include "../UI/Arrange/ClipInfoBar.h"
#include "../UI/Inspector/InspectorPanel.h"
#include "../UI/LowerZone.h"
#include "../Render/ExportService.h"
#include "../UI/Plugins/PluginMenus.h"
#include "../Plugins/BuiltInPlugins.h"
#include "../Plugins/LeadPlugin.h"
#include "../Plugins/SynthPlugin.h"
#include "../UI/Common/ProgressWindow.h"
#include "../UI/Common/ProjectLoadWindow.h"
#include "../UI/Common/StatusBar.h"
#include "Shared/LookAndFeel/Palette.h"
#include "../UI/Transport/MetronomePanel.h"
#include "../UI/Transport/TransportBar.h"

namespace cdaw
{
    namespace
    {
        struct NoProjectPlaceholder : public juce::Component
        {
            void paint (juce::Graphics& g) override
            {
                g.fillAll (Palette::laneBackground);
                g.setColour (Palette::textDim);
                g.setFont (juce::FontOptions (18.0f));
                g.drawText ("No project open. Use File > New Project or Open Project.", getLocalBounds(), juce::Justification::centred);
            }
        };
    }

    MainComponent::MainComponent()
    {
        auto& ctx = AppContext::get();

        statusBar = std::make_unique<StatusBar> (ctx.engine());
        statusBar->onDeviceClicked = [&ctx] { AudioDeviceSetup::showAudioSettings (ctx.engine()); };
        ctx.postStatus = [sb = juce::Component::SafePointer<StatusBar> (statusBar.get())] (const juce::String& m)
        {
            if (sb != nullptr)
                sb->showMessage (m);
        };

        addAndMakeVisible (menuBar);
        addAndMakeVisible (*statusBar);

        ctx.commandManager.registerAllCommandsForTarget (this);
        ctx.commandManager.setFirstCommandTarget (this);

        if (auto keys = ctx.settings.getXml (SettingKeys::keyMappings))
            ctx.commandManager.getKeyMappings()->restoreFromXml (*keys);

        ctx.commandManager.getKeyMappings()->addChangeListener (this);
        MetronomePanel::upgradeStoredSound (ctx.engine());
        setWantsKeyboardFocus (true);
        lowerZoneHeight = ctx.settings.getInt (SettingKeys::lowerZoneHeight, 460);

        sessionChanged();
        setSize (1500, 900);
        startTimer (500);
    }

    MainComponent::~MainComponent()
    {
        auto& ctx = AppContext::get();
        ctx.commandManager.getKeyMappings()->removeChangeListener (this);
        ctx.commandManager.setFirstCommandTarget (nullptr);
        ctx.postStatus = nullptr;
        PluginMenus::closePluginManager();
        inspector.reset();
        lowerZone.reset();
        arrangeView.reset();
        clipInfoBar.reset();
        transportBar.reset();
    }

    ProjectSession* MainComponent::getSession() const
    {
        auto& s = AppContext::get().session;
        return s != nullptr && s->isValid() ? s.get() : nullptr;
    }

    void MainComponent::changeListenerCallback (juce::ChangeBroadcaster*)
    {
        auto& ctx = AppContext::get();

        if (auto xml = ctx.commandManager.getKeyMappings()->createXml (true))
            ctx.settings.setXml (SettingKeys::keyMappings, xml.get());
    }

    void MainComponent::timerCallback()
    {
        updateTitle();
        AppContext::get().commandManager.commandStatusChanged();
    }

    void MainComponent::paint (juce::Graphics& g)
    {
        g.fillAll (Palette::windowBackground);
    }

    void MainComponent::resized()
    {
        auto r = getLocalBounds();
        menuBar.setBounds (r.removeFromTop (24));
        statusBar->setBounds (r.removeFromBottom (24));

        if (transportBar != nullptr)
            transportBar->setBounds (r.removeFromTop (54));

        if (clipInfoBar != nullptr)
            clipInfoBar->setBounds (r.removeFromTop (ClipInfoBar::barHeight));

        if (lowerZone != nullptr)
        {
            lowerZone->setVisible (showLowerZone);
            if (showLowerZone)
                lowerZone->setBounds (r.removeFromBottom (juce::jlimit (120, juce::jmax (120, r.getHeight() - 150), lowerZoneHeight)));
        }

        if (inspector != nullptr)
        {
            inspector->setVisible (showInspector);
            if (showInspector)
                inspector->setBounds (r.removeFromLeft (270));
        }

        if (arrangeView != nullptr)
            arrangeView->setBounds (r);

        if (placeholder != nullptr)
            placeholder->setBounds (r);
    }

    void MainComponent::sessionChanged()
    {
        inspector.reset();
        lowerZone.reset();
        arrangeView.reset();
        clipInfoBar.reset();
        transportBar.reset();
        placeholder.reset();

        if (auto* s = getSession())
        {
            auto& ctx = AppContext::get();
            transportBar = std::make_unique<TransportBar> (s->getEdit(), s->getViewState(), ctx.commandManager);
            clipInfoBar = std::make_unique<ClipInfoBar> (s->getEdit(), s->getViewState());
            arrangeView = std::make_unique<ArrangeView> (*s, s->getViewState());
            arrangeView->onTrackCommand = [this] (int cmd) { performTrackCommand (cmd); };
            arrangeView->onEditLyrics = [this] (te::ArrangerClip& section)
            {
                setLowerZoneVisible (true, (int) LowerZone::Page::notes);
                lowerZone->editLyrics (section);
            };
            arrangeView->onOpenClipEditor = [this] (te::Clip& clip)
            {
                if (auto mc = dynamic_cast<te::MidiClip*> (&clip))
                {
                    lowerZone->editClip (*mc);
                    setLowerZoneVisible (true, (int) LowerZone::Page::editor);
                }
            };

            inspector = std::make_unique<InspectorPanel> (s->getViewState());
            lowerZone = std::make_unique<LowerZone> (s->getViewState());
            lowerZone->onResizeRequest = [this] (int h)
            {
                lowerZoneHeight = h;
                AppContext::get().settings.setInt (SettingKeys::lowerZoneHeight, lowerZoneHeight);
                resized();
            };
            lowerZone->onClose = [this] { setLowerZoneVisible (false, -1); };
            lowerZone->onTrackMenu = [this] (te::Track& t) { if (arrangeView) arrangeView->showTrackMenu (t); };
            inspector->onDrumMapChanged = [this] (te::Track& t) { if (lowerZone) lowerZone->drumMapChanged (t); };
            addChildComponent (*lowerZone);

            addAndMakeVisible (*transportBar);
            addAndMakeVisible (*clipInfoBar);
            addAndMakeVisible (*arrangeView);
            addAndMakeVisible (*inspector);

            // Bottom panel: always opens on the mixer; whether it is shown is remembered.
            auto& settings = AppContext::get().settings;
            showLowerZone = settings.getBool (SettingKeys::lowerZoneVisible, true);
            lowerZone->showPage (LowerZone::Page::mixer);
        }
        else
        {
            placeholder = std::make_unique<NoProjectPlaceholder>();
            addAndMakeVisible (*placeholder);
        }

        resized();
        updateTitle();
        menuItemsChanged();
        AppContext::get().commandManager.commandStatusChanged();
        grabKeyboardFocus();
    }

    void MainComponent::updateTitle()
    {
        if (auto* w = findParentComponentOfClass<juce::DocumentWindow>())
        {
            juce::String title = "CDAW";

            if (auto* s = getSession())
                title = s->getName() + (s->hasChangedSinceSaved() ? " *" : "") + " - CDAW";

            if (title != lastTitle)
            {
                lastTitle = title;
                w->setName (title);
            }
        }
    }

    //==============================================================================
    void MainComponent::openProjectChecked (const juce::File& editFile)
    {
        auto autosave = ProjectSession::findNewerAutosave (editFile);

        if (autosave == juce::File())
        {
            openProject (editFile);
            return;
        }

        auto options = juce::MessageBoxOptions::makeOptionsYesNo (juce::MessageBoxIconType::QuestionIcon,
            "Recover unsaved changes?",
            "\"" + editFile.getFileNameWithoutExtension() + "\" has an autosave from "
              + autosave.getLastModificationTime().toString (true, true, false)
              + " that is newer than the saved project (CDAW may have closed unexpectedly).\n\n"
                "Open the recovered version? You can then save it, or close without saving to go back.",
            "Recover", "Open last save", this);

        juce::AlertWindow::showAsync (options, [this, editFile, autosave] (int result)
        {
            if (result == 1)
            {
                openProject (editFile, autosave);
                statusBar->showMessage ("Recovered unsaved changes - save to keep them");
            }
            else
            {
                autosave.deleteFile();
                openProject (editFile);
            }
        });
    }

    void MainComponent::openProject (const juce::File& editFile, const juce::File& recoverFrom)
    {
        auto& ctx = AppContext::get();

        // (At startup the window isn't showing yet: the splash shows progress instead.)
        std::unique_ptr<ProjectLoadWindow> loadWindow;

        if (isShowing())
            loadWindow = std::make_unique<ProjectLoadWindow> (editFile.getFileNameWithoutExtension(), *this);

        auto showStep = [this, &loadWindow] (const juce::String& text, double progress)
        {
            if (loadWindow != nullptr)
                loadWindow->setStep (text, progress);
            else if (onOpenProgressWhileHidden)
                onOpenProgressWhileHidden (text, progress);
        };

        showStep ("Reading the project", 0.03);

        // Check the file can be read before closing the current project, so a damaged file
        // doesn't leave an empty window behind.
        juce::ValueTree stateRead;

        if (! ProjectSession::isReadable (ctx.engine(), editFile, recoverFrom, &stateRead))
        {
            auto backups = editFile.getParentDirectory().getChildFile ("Backups");
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Open Project",
                                                    "Could not read " + editFile.getFullPathName() + "."
                                                      + (backups.isDirectory() ? "\n\nEarlier versions are in " + backups.getFullPathName() : juce::String()),
                                                    "OK", this);
            juce::Logger::writeToLog ("FAILED to read project " + editFile.getFullPathName());
            return;
        }

        if (ctx.session != nullptr)
            showStep ("Closing " + ctx.session->getName(), 0.08);

        inspector.reset();
        lowerZone.reset();
        arrangeView.reset();
        clipInfoBar.reset();
        transportBar.reset();
        ClipOps::cancelRunningImport();
        ctx.session.reset();

        // Most of the wait is usually the third-party plugins loading, one after another.
        constexpr double pluginsFrom = 0.15, pluginsTo = 0.8;
        const int numPlugins = ProjectSession::countExternalPlugins (stateRead);
        int pluginsStarted = 0;

        showStep (numPlugins > 0 ? "Loading plugins" : "Loading tracks", pluginsFrom);

        std::unique_ptr<ProjectSession> session;

        {
            const juce::ScopedValueSetter<std::function<void (const juce::String&)>> reportPlugins (ctx.engineHost.getBehaviour().onLoadingPlugin,
                [&] (const juce::String& pluginName)
                {
                    showStep ("Loading plugin " + juce::String (juce::jmin (++pluginsStarted, numPlugins)) + " of " + juce::String (numPlugins) + ": " + pluginName,
                              pluginsFrom + (pluginsTo - pluginsFrom) * (pluginsStarted - 1) / juce::jmax (1, numPlugins));
                });

            session = std::make_unique<ProjectSession> (ctx.engine(), editFile, recoverFrom, stateRead,
                                                        [&showStep, pluginsTo] { showStep ("Preparing the audio", pluginsTo); });
        }

        if (! session->isValid())
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Open Project",
                                                    "Could not open " + editFile.getFullPathName());
            ctx.settings.removeRecentProject (editFile);
            juce::Logger::writeToLog ("FAILED to open project " + editFile.getFullPathName());
        }
        else
        {
            // An old .tracktionedit continues as <Name>.cdaw, so remember the new file.
            if (session->getEditFile() != editFile)
                ctx.settings.removeRecentProject (editFile);

            ctx.session = std::move (session);
            ctx.settings.addRecentProject (ctx.session->getEditFile());
            statusBar->showMessage ("Opened " + editFile.getFullPathName());
            juce::Logger::writeToLog ("Opened project " + editFile.getFullPathName());

            // At startup the window isn't showing yet: Main checks once it is.
            if (isShowing())
                juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)]
                                                 { if (safe != nullptr) safe->checkProjectHealth(); });
        }

        showStep ("Building the display", 0.92);
        sessionChanged();
    }

    void MainComponent::commitNotes()
    {
        if (lowerZone != nullptr)
            if (auto* notes = lowerZone->getNotesPage())
                notes->commitPendingEdits();
    }

    void MainComponent::confirmDiscardOrSave (std::function<void (bool)> onDone)
    {
        commitNotes();   // so typing that hasn't been written yet counts as a change
        auto* s = getSession();

        // A take being recorded only becomes part of the project when recording stops.
        if (s != nullptr && s->stopRecordingKeepingTakes())
            statusBar->showMessage ("Recording stopped");

        if (s == nullptr || ! s->hasChangedSinceSaved())
        {
            onDone (true);
            return;
        }

        auto options = juce::MessageBoxOptions::makeOptionsYesNoCancel (juce::MessageBoxIconType::QuestionIcon,
                                                                        "Save changes?",
                                                                        "Save changes to \"" + s->getName() + "\" first?",
                                                                        "Save", "Don't save", "Cancel", this);

        juce::AlertWindow::showAsync (options, [this, onDone] (int result)
        {
            if (result == 1)       saveProject (onDone);
            else if (result == 2)  { if (auto* sess = getSession()) sess->discardAutosave(); onDone (true); }
            else                   onDone (false);
        });
    }

    void MainComponent::newProjectDialog (const juce::File& templateFile)
    {
        confirmDiscardOrSave ([this, templateFile] (bool ok)
        {
            if (! ok)
                return;

            const bool fromTemplate = templateFile.existsAsFile();
            auto* aw = new juce::AlertWindow (fromTemplate ? "New Project from \"" + templateFile.getFileNameWithoutExtension() + "\"" : "New Project",
                                              "Project name:", juce::MessageBoxIconType::NoIcon, this);
            aw->addTextEditor ("name", "Untitled");
            aw->addButton ("Create", 1, juce::KeyPress (juce::KeyPress::returnKey));
            aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));

            aw->enterModalState (true, juce::ModalCallbackFunction::create ([this, aw, templateFile, fromTemplate] (int result)
            {
                if (result == 1)
                {
                    auto& ctx = AppContext::get();
                    auto folder = ctx.settings.getProjectsFolder();
                    folder.createDirectory();
                    auto file = ProjectSession::createProjectFolder (folder, aw->getTextEditorContents ("name"));

                    if (fromTemplate && ! TemplateOps::createProjectFromTemplate (templateFile, file))
                        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "New Project",
                                                                "Could not read the template " + templateFile.getFullPathName()
                                                                  + ". The project starts empty.", "OK", this);

                    openProject (file);

                    if (auto* s = getSession())
                        s->save();
                }
            }), true);
        });
    }

    void MainComponent::openProjectDialog()
    {
        confirmDiscardOrSave ([this] (bool ok)
        {
            if (! ok)
                return;

            auto& ctx = AppContext::get();
            chooser = std::make_unique<juce::FileChooser> ("Open Project", ctx.settings.getProjectsFolder(),
                                                           ProjectSession::getProjectFilePattern());
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [this] (const juce::FileChooser& fc)
                                  {
                                      if (fc.getResult().existsAsFile())
                                          openProjectChecked (fc.getResult());
                                  });
        });
    }

    void MainComponent::showSaveFailed (const juce::File& file)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Save failed",
                                                "Could not write " + file.getFullPathName() + ".\n\n"
                                                "The disk may be full, the folder read-only, or the file locked by another program "
                                                "(e.g. a sync tool or virus scanner). Your changes are still open: try again, or use Save As.",
                                                "OK", this);
    }

    void MainComponent::checkProjectHealth()
    {
        auto* s = getSession();

        if (s == nullptr)
            return;

        if (s->getReconnectedFileCount() > 0)
            statusBar->showMessage ("Reconnected " + juce::String (s->getReconnectedFileCount()) + " audio file(s) that had moved");

        // Things the project needs that aren't there: say so now rather than leaving silent clips.
        MissingFilesDialog::show (*s);
    }

    void MainComponent::saveProject (std::function<void (bool)> onDone)
    {
        commitNotes();
        auto* s = getSession();
        bool ok = s != nullptr && s->save();
        statusBar->showMessage (ok ? "Saved " + s->getName() : juce::String ("Save failed - see the log"));
        updateTitle();

        if (! ok && s != nullptr)
            showSaveFailed (s->getEditFile());

        if (onDone)
            onDone (ok);
    }

    void MainComponent::saveProjectAsDialog (std::function<void (bool)> onDone)
    {
        auto* s = getSession();

        if (s == nullptr)
            return;

        commitNotes();
        auto& ctx = AppContext::get();
        chooser = std::make_unique<juce::FileChooser> ("Save Project As (choose a new project name)",
                                                       ctx.settings.getProjectsFolder().getChildFile (s->getName() + " copy"),
                                                       "*" + juce::String (ProjectSession::projectFileSuffix));
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this, onDone] (const juce::FileChooser& fc)
                              {
                                  auto result = fc.getResult();
                                  bool ok = false;

                                  if (result != juce::File())
                                      if (auto* sess = getSession())
                                      {
                                          auto file = ProjectSession::resolveSaveAsTarget (result);
                                          ok = file == sess->getEditFile() ? sess->save() : sess->saveAs (file);
                                          updateTitle();
                                          statusBar->showMessage (ok ? "Saved as " + file.getFullPathName() : juce::String ("Save As failed"));

                                          if (! ok)
                                              showSaveFailed (file);
                                      }

                                  if (onDone)
                                      onDone (ok);
                              });
    }

    void MainComponent::saveNewVersionDialog()
    {
        auto* s = getSession();
        if (s == nullptr)
            return;

        commitNotes();
        auto next = ProjectVersions::getNextVersionFile (s->getEditFile());
        auto* aw = new juce::AlertWindow ("Save New Version",
                                          "Saves as " + next.getFileName() + " next to " + s->getEditFile().getFileName()
                                            + " (which stays as last saved) and continues in it.\n\nWhat's new in this version? (optional)",
                                          juce::MessageBoxIconType::NoIcon, this);
        aw->addTextEditor ("note", {});
        aw->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
        aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));

        aw->enterModalState (true, juce::ModalCallbackFunction::create ([this, aw, next] (int result)
        {
            auto* sess = getSession();
            if (result != 1 || sess == nullptr)
                return;

            auto file = sess->saveNewVersion (aw->getTextEditorContents ("note"));

            if (file == juce::File())
            {
                statusBar->showMessage ("Save New Version failed - see the log");
                showSaveFailed (next);
                return;
            }

            AppContext::get().settings.addRecentProject (file);
            statusBar->showMessage ("Saved new version " + file.getFileName());
            updateTitle();
            menuItemsChanged();
        }), true);
    }

    juce::PopupMenu MainComponent::createVersionsMenu()
    {
        juce::PopupMenu m;
        auto* s = getSession();

        if (s == nullptr)
            return m;

        m.addCommandItem (&AppContext::get().commandManager, CommandIDs::saveNewVersion);
        m.addSeparator();

        for (auto& v : ProjectVersions::list (s->getEditFile()))
        {
            const bool current = v.file == s->getEditFile();
            auto label = v.file.getFileNameWithoutExtension() + "   " + v.modified.formatted ("%d %b %Y %H:%M");

            if (v.note.isNotEmpty())
                label << juce::String::fromUTF8 ("   \xe2\x80\x94 ") << v.note;

            m.addItem (label, ! current, current, [this, file = v.file]
            {
                confirmDiscardOrSave ([this, file] (bool ok) { if (ok) openProjectChecked (file); });
            });
        }

        return m;
    }

    void MainComponent::saveAsTemplateDialog()
    {
        auto* s = getSession();
        if (s == nullptr)
            return;

        commitNotes();
        TemplateDialogs::askNameAndSave (this, "Save as Template", s->getName(), TemplateOps::getTemplatesFolder(), TemplateOps::templateSuffix,
                                         [this] (const juce::File& f)
                                         {
                                             auto* sess = getSession();
                                             return sess != nullptr && TemplateOps::saveTemplate (sess->getEdit(), f);
                                         },
                                         [this] (const juce::File& f)
                                         {
                                             statusBar->showMessage (f != juce::File() ? "Saved template \"" + f.getFileNameWithoutExtension() + "\" (File > New from Template)"
                                                                                       : juce::String ("Could not save the template"));
                                             menuItemsChanged();
                                         });
    }

    juce::PopupMenu MainComponent::createTemplatesMenu()
    {
        juce::PopupMenu m;
        auto templates = TemplateOps::listFiles (TemplateOps::getTemplatesFolder(), TemplateOps::templateSuffix);

        if (templates.isEmpty())
            m.addItem ("(none yet: set up a project, then File > Save as Template)", false, false, [] {});

        for (auto& f : templates)
            m.addItem (f.getFileNameWithoutExtension(), [this, f] { newProjectDialog (f); });

        m.addSeparator();
        m.addItem ("Open Templates Folder", [] { TemplateOps::getTemplatesFolder().startAsProcess(); });
        return m;
    }

    void MainComponent::importAudioDialog()
    {
        auto* s = getSession();
        if (s == nullptr)
            return;

        chooser = std::make_unique<juce::FileChooser> ("Import Audio", juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                       "*.wav;*.wave;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                                | juce::FileBrowserComponent::canSelectMultipleItems,
                              [this] (const juce::FileChooser& fc)
                              {
                                  auto* sess = getSession();
                                  if (sess == nullptr || fc.getResults().isEmpty())
                                      return;

                                  auto* track = arrangeView != nullptr ? dynamic_cast<te::AudioTrack*> (arrangeView->getFirstSelectedTrack()) : nullptr;
                                  auto copy = AppContext::get().settings.getBool (SettingKeys::copyImportedFiles, true);
                                  auto clips = ClipOps::importAudioFiles (*sess, fc.getResults(), track, sess->getTransport().getPosition(), copy);
                                  statusBar->showMessage ("Imported " + juce::String (clips.size()) + " file(s)");
                              });
    }

    void MainComponent::importMidiDialog()
    {
        if (getSession() == nullptr)
            return;

        chooser = std::make_unique<juce::FileChooser> ("Import MIDI", juce::File::getSpecialLocation (juce::File::userMusicDirectory), "*.mid;*.midi");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc)
        {
            auto* sess = getSession();
            auto file = fc.getResult();

            if (sess == nullptr || ! file.existsAsFile())
                return;

            auto& edit = sess->getEdit();
            edit.getUndoManager().beginNewTransaction ("Import MIDI");

            auto* target = arrangeView != nullptr ? dynamic_cast<te::AudioTrack*> (arrangeView->getFirstSelectedTrack()) : nullptr;
            if (target == nullptr || TrackOps::getKind (*target) != TrackKind::instrument)
                target = TrackOps::addInstrumentTrack (edit, &sess->getSelectionManager(), nullptr,
                                                       arrangeView != nullptr ? arrangeView->getFirstSelectedTrack() : nullptr).get();

            if (target != nullptr)
            {
                if (auto mc = te::createClipFromFile (file, *target, false))
                {
                    mc->setStart (sess->getTransport().getPosition(), false, true);
                    statusBar->showMessage ("Imported " + file.getFileName() + " onto " + target->getName());
                }
                else
                {
                    statusBar->showMessage ("Could not read " + file.getFileName());
                }
            }
        });
    }

    void MainComponent::exportMidiDialog()
    {
        auto* s = getSession();
        if (s == nullptr)
            return;

        chooser = std::make_unique<juce::FileChooser> ("Export MIDI", s->getMidiFolder().getChildFile (s->getName() + ".mid"), "*.mid");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this] (const juce::FileChooser& fc)
        {
            auto* sess = getSession();
            auto dest = fc.getResult();

            if (sess == nullptr || dest == juce::File())
                return;

            juce::Array<te::MidiClip*> clips;
            for (auto c : ClipOps::getSelectedClips (sess->getSelectionManager()))
                if (auto mc = dynamic_cast<te::MidiClip*> (c))
                    clips.add (mc);

            auto ok = ExportService::exportMidi (sess->getEdit(), clips, dest.withFileExtension (".mid"));
            statusBar->showMessage (ok ? "Exported " + dest.getFileName() + (clips.isEmpty() ? " (all MIDI clips)" : " (selected clips)")
                                       : juce::String ("No MIDI clips to export"));
        });
    }

    static void showDawProjectReport (juce::Component* parent, const juce::String& title, const DawProject::Report& report)
    {
        juce::AlertWindow::showMessageBoxAsync (report.notes.isEmpty() ? juce::MessageBoxIconType::InfoIcon : juce::MessageBoxIconType::WarningIcon,
                                                title, report.summary(), "OK", parent);
    }

    void MainComponent::importDawProjectDialog()
    {
        confirmDiscardOrSave ([this] (bool ok)
        {
            if (! ok)
                return;

            chooser = std::make_unique<juce::FileChooser> ("Import DAWproject", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory),
                                                           "*" + juce::String (DawProject::fileExtension));
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [this] (const juce::FileChooser& fc)
            {
                auto source = fc.getResult();
                if (! source.existsAsFile())
                    return;

                // A new CDAW project next to the others, named after the file.
                auto& ctx = AppContext::get();
                ctx.settings.getProjectsFolder().createDirectory();
                auto file = ProjectSession::createProjectFolder (ctx.settings.getProjectsFolder(), source.getFileNameWithoutExtension());
                openProject (file);

                auto* sess = getSession();
                if (sess == nullptr)
                    return;

                DawProject::Report report;
                juce::Result result = juce::Result::ok();

                {
                    ProgressWindow progress ("Importing " + source.getFileName(), this);
                    DawProject::ImportOptions options;
                    options.progress = [&progress] (double p, const juce::String& message) { progress.update (p, message); };

                    result = DawProject::importInto (sess->getEdit(), source, sess->getAudioFolder().getChildFile ("Imported"), report, options);
                    progress.update (1.0, "Saving...");
                    sess->getEdit().getUndoManager().clearUndoHistory();
                    sess->save();
                }

                updateTitle();

                if (result.failed())
                {
                    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Import DAWproject", result.getErrorMessage(), "OK", this);
                    return;
                }

                statusBar->showMessage ("Imported " + source.getFileName() + " as " + file.getFullPathName());
                showDawProjectReport (this, "Imported " + source.getFileName(), report);
            });
        });
    }

    void MainComponent::importCubaseProjectDialog()
    {
        confirmDiscardOrSave ([this] (bool ok)
        {
            if (! ok)
                return;

            auto start = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
            if (start.getChildFile ("Cubase Projects").isDirectory())
                start = start.getChildFile ("Cubase Projects");

            chooser = std::make_unique<juce::FileChooser> ("Import Cubase Project", start, "*" + juce::String (CubaseProject::fileExtension));
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [this] (const juce::FileChooser& fc)
            {
                auto source = fc.getResult();
                if (! source.existsAsFile())
                    return;

                auto* aw = new juce::AlertWindow (
                    "Import Cubase Project",
                    "Cubase's own effects only run inside Cubase. CDAW replaces them with its own where they sound the same "
                    "(Frequency by the EQ, Compressor by C-Comp).\n\n"
                    "Should it also use CDAW effects that only sound similar (limiters, tube and vintage compressors, "
                    "the de-esser...)? The import report lists them, so you can listen.",
                    juce::MessageBoxIconType::QuestionIcon, this);
                aw->addTextEditor ("name", source.getFileNameWithoutExtension(), "Name of the new CDAW project:");
                aw->addButton ("Also similar ones", 1);
                aw->addButton ("Only the same sound", 2);
                aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));

                aw->enterModalState (true, juce::ModalCallbackFunction::create ([this, aw, source] (int result)
                {
                    if (result != 0)
                        importCubaseProject (source, result == 1, aw->getTextEditorContents ("name"));
                }), true);
            });
        });
    }

    void MainComponent::importCubaseProject (const juce::File& source, bool matchSimilarPlugins, const juce::String& projectName)
    {
        auto& ctx = AppContext::get();
        ctx.settings.getProjectsFolder().createDirectory();
        auto file = ProjectSession::createProjectFolder (ctx.settings.getProjectsFolder(),
                                                         projectName.trim().isNotEmpty() ? projectName : source.getFileNameWithoutExtension());
        openProject (file);

        auto* sess = getSession();
        if (sess == nullptr)
            return;

        // Plugins load and audio files are copied: this can take a while.
        DawProject::Report report;
        juce::Result result = juce::Result::ok();

        {
            ProgressWindow progress ("Importing " + source.getFileName(), this);
            CubaseProject::ImportOptions options;
            options.matchSimilarPlugins = matchSimilarPlugins;
            options.progress = [&progress] (double p, const juce::String& message) { progress.update (p, message); };
            result = CubaseProject::importInto (sess->getEdit(), source, sess->getAudioFolder().getChildFile ("Imported"), report, options);
            progress.update (1.0, "Saving...");
            sess->getEdit().getUndoManager().clearUndoHistory();
            sess->save();
        }

        updateTitle();

        if (result.failed())
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Import Cubase Project", result.getErrorMessage(), "OK", this);
            return;
        }

        statusBar->showMessage ("Imported " + source.getFileName() + " as " + file.getFullPathName());
        showDawProjectReport (this, "Imported " + source.getFileName(), report);
    }

    void MainComponent::exportDawProjectDialog()
    {
        auto* s = getSession();
        if (s == nullptr)
            return;

        chooser = std::make_unique<juce::FileChooser> ("Export DAWproject", s->getProjectFolder().getChildFile (s->getName() + DawProject::fileExtension),
                                                       "*" + juce::String (DawProject::fileExtension));
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this] (const juce::FileChooser& fc)
        {
            auto* sess = getSession();
            auto dest = fc.getResult();

            if (sess == nullptr || dest == juce::File())
                return;

            dest = dest.withFileExtension (DawProject::fileExtension);
            DawProject::Report report;
            auto result = DawProject::exportTo (sess->getEdit(), dest, report);

            if (result.failed())
            {
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Export DAWproject", result.getErrorMessage(), "OK", this);
                return;
            }

            statusBar->showMessage ("Exported " + dest.getFullPathName());
            showDawProjectReport (this, "Exported " + dest.getFileName(), report);
        });
    }

    void MainComponent::checkForPluginUpdates()
    {
        auto source = PluginUpdates::findSourceFolder (juce::File::getSpecialLocation (juce::File::currentExecutableFile));

        if (source == juce::File())
        {
            juce::AlertWindow::showAsync (juce::MessageBoxOptions::makeOptionsOk (juce::MessageBoxIconType::InfoIcon,
                "Check for Plugin Updates",
                "This copy of CDAW isn't in a CDAW source folder, so it can't rebuild itself with newer plugins. "
                "The plugins are built into CDAW, so they're updated with CDAW itself.", "OK", this), nullptr);
            return;
        }

        if (checkingPluginUpdates)
            return;

        checkingPluginUpdates = true;
        statusBar->showMessage ("Checking for plugin updates...");

        juce::Component::SafePointer<MainComponent> self (this);
        juce::Thread::launch ([self, source]
        {
            auto status = PluginUpdates::check (source, PluginUpdates::builtFrom());

            juce::MessageManager::callAsync ([self, source, status]
            {
                if (self != nullptr)
                    self->showPluginUpdateStatus (source, status);
            });
        });
    }

    void MainComponent::showPluginUpdateStatus (const juce::File& source, const PluginUpdates::Status& status)
    {
        using State = PluginUpdates::Status::State;
        checkingPluginUpdates = false;
        statusBar->showMessage ({});

        const juce::String title ("Check for Plugin Updates");
        auto tell = [this, &title] (juce::MessageBoxIconType icon, const juce::String& message)
        {
            juce::AlertWindow::showAsync (juce::MessageBoxOptions::makeOptionsOk (icon, title, message, "OK", this), nullptr);
        };

        juce::String message;

        switch (status.state)
        {
            case State::upToDate:
                tell (juce::MessageBoxIconType::InfoIcon, "CDAW's plugins are the latest version (" + status.current + ").");
                return;

            case State::localChanges:
                tell (juce::MessageBoxIconType::InfoIcon,
                      "third_party/cdaw-plugins has uncommitted changes, which an update would mix up with the new version. "
                      "Commit them in cdaw-plugins, or discard them, then check again.");
                return;

            case State::failed:
                tell (juce::MessageBoxIconType::WarningIcon, "Couldn't check for plugin updates.\n\n" + status.error);
                return;

            case State::notOnMain:
                message << "CDAW's plugins are at " << status.current << ", which isn't on cdaw-plugins' main, "
                        << "such as a branch you're trying out. Updating replaces them with main (" << status.latest << ").";
                break;

            case State::newer:
            {
                const int count = status.changes.size() + status.moreChanges;
                message << "cdaw-plugins has " << count << (count == 1 ? " change" : " changes")
                        << " that this CDAW doesn't have yet:\n\n";

                for (auto& change : status.changes)
                    message << juce::String::fromUTF8 ("\xe2\x80\xa2 ") << change << "\n";

                if (status.moreChanges > 0)
                    message << "and " << status.moreChanges << " more\n";
                break;
            }
        }

        message << "\nUpdate and Restart closes CDAW, rebuilds it with the new plugins in a console window "
                   "(usually a few minutes) and starts it again. The new plugin version is left staged in CDAW's git, "
                   "to commit like your other changes.\n\n"
                   "The VST3s installed for other hosts (Cubase and the like) aren't changed: update those with the installer in cdaw-plugins.";

        juce::Component::SafePointer<MainComponent> self (this);
        auto options = juce::MessageBoxOptions::makeOptionsOkCancel (juce::MessageBoxIconType::QuestionIcon, title, message,
                                                                    "Update and Restart", "Later", this);

        juce::AlertWindow::showAsync (options, [self, source] (int result)
        {
            if (result != 1 || self == nullptr)
                return;

            self->confirmDiscardOrSave ([self, source] (bool ok)
            {
                if (! ok)
                    return;

                if (PluginUpdates::startUpdate (source))
                {
                    juce::JUCEApplication::quit();
                    return;
                }

                if (self != nullptr)
                    juce::AlertWindow::showAsync (juce::MessageBoxOptions::makeOptionsOk (juce::MessageBoxIconType::WarningIcon,
                        "Check for Plugin Updates",
                        "Couldn't start " + PluginUpdates::updateScriptName() + " in " + source.getFullPathName() + ". CDAW stays open.",
                        "OK", self.getComponent()), nullptr);
            });
        });
    }

    void MainComponent::openPluginFromFileDialog()
    {
        if (getSession() == nullptr)
            return;

        chooser = std::make_unique<juce::FileChooser> ("Open VST3 plugin", AppSettings::getDefaultVst3Folder(), "*.vst3");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                                | juce::FileBrowserComponent::canSelectDirectories,
                              [this] (const juce::FileChooser& fc)
        {
            auto file = fc.getResult();
            auto* s = getSession();

            if (file == juce::File() || s == nullptr)
                return;

            juce::OwnedArray<juce::PluginDescription> types;

            for (auto* format : AppContext::get().engine().getPluginManager().pluginFormatManager.getFormats())
                if (format->getName() == "VST3")
                    format->findAllTypesForFile (types, file.getFullPathName());

            if (types.isEmpty())
            {
                statusBar->showMessage ("No VST3 plugin found in " + file.getFileName());
                return;
            }

            // Tracktion only instantiates plugins present in the known-plugin list.
            AppContext::get().engine().getPluginManager().knownPluginList.addType (*types[0]);

            auto& edit = s->getEdit();
            auto plugin = edit.getPluginCache().createNewPlugin (te::ExternalPlugin::xmlTypeName, *types[0]);

            if (plugin == nullptr)
            {
                statusBar->showMessage ("Could not load " + types[0]->name);
                return;
            }

            auto* track = arrangeView != nullptr ? arrangeView->getFirstSelectedTrack() : nullptr;
            if (track == nullptr)
                track = te::getFirstAudioTrack (edit);

            if (track != nullptr)
            {
                edit.getUndoManager().beginNewTransaction ("Insert plugin");
                track->pluginList.insertPlugin (plugin, 0, nullptr);
            }

            plugin->showWindowExplicitly();
            statusBar->showMessage ("Loaded " + types[0]->name + (track != nullptr ? " on " + track->getName() : juce::String()));
        });
    }

    void MainComponent::addInstrumentTrackMenu()
    {
        auto* s = getSession();
        if (s == nullptr)
            return;

        auto& pm = AppContext::get().engine().getPluginManager();
        juce::PopupMenu m;

        juce::Array<juce::PluginDescription> instruments;
        for (auto& d : pm.knownPluginList.getTypes())
            if (d.isInstrument)
                instruments.add (d);

        std::sort (instruments.begin(), instruments.end(), [] (const auto& a, const auto& b) { return a.name.compareIgnoreCase (b.name) < 0; });

        auto addTrackWith = [this] (juce::PluginDescription desc)
        {
            if (auto* sess = getSession())
            {
                auto& edit = sess->getEdit();
                edit.getUndoManager().beginNewTransaction ("Add instrument track");
                auto after = arrangeView != nullptr ? arrangeView->getFirstSelectedTrack() : nullptr;
                auto track = TrackOps::addInstrumentTrack (edit, &sess->getSelectionManager(), &desc, after);

                // VST3s, C-Synth and C-Lead open their window straight away (the other built-ins have a plain one).
                if (track != nullptr)
                    if (auto p = track->pluginList.getPlugins().getFirst())
                        if (dynamic_cast<te::ExternalPlugin*> (p.get()) != nullptr || p->getPluginType() == SynthPlugin::xmlTypeName
                                                                                          || p->getPluginType() == LeadPlugin::xmlTypeName)
                            p->showWindowExplicitly();
            }
        };

        m.addSectionHeader ("VST3 instruments");

        if (instruments.isEmpty())
            m.addItem ("(none found - use Plugins > Scan for Plugins)", false, false, [] {});

        for (auto& d : instruments)
            m.addItem (d.name + "   (" + d.manufacturerName + ")", [addTrackWith, d] { addTrackWith (d); });

        m.addSectionHeader ("Built-in");
        m.addItem ("C-Synth", [addTrackWith] { addTrackWith (BuiltInPlugins::getSynthDescription()); });
        m.addItem ("C-Lead", [addTrackWith] { addTrackWith (BuiltInPlugins::getLeadDescription()); });
        m.addItem ("4OSC Synth", [addTrackWith] { addTrackWith (te::PluginManager::createBuiltInPluginDescription<te::FourOscPlugin> (true)); });
        m.addItem ("Sampler", [addTrackWith] { addTrackWith (te::PluginManager::createBuiltInPluginDescription<te::SamplerPlugin> (true)); });
        m.addSeparator();
        m.addItem ("Empty instrument track", [this]
        {
            if (auto* sess = getSession())
            {
                sess->getEdit().getUndoManager().beginNewTransaction ("Add instrument track");
                TrackOps::addInstrumentTrack (sess->getEdit(), &sess->getSelectionManager(), nullptr,
                                              arrangeView != nullptr ? arrangeView->getFirstSelectedTrack() : nullptr);
            }
        });

        m.showMenuAsync ({});
    }

    void MainComponent::setLowerZoneVisible (bool visible, int page)
    {
        showLowerZone = visible && lowerZone != nullptr;

        if (showLowerZone && page >= 0)
            lowerZone->showPage ((LowerZone::Page) page);

        auto& settings = AppContext::get().settings;
        settings.setInt (SettingKeys::lowerZoneHeight, lowerZoneHeight);
        settings.setBool (SettingKeys::lowerZoneVisible, showLowerZone);
        if (lowerZone != nullptr)
            settings.setInt (SettingKeys::lowerZonePage, (int) lowerZone->getPage());
        resized();
    }

    void MainComponent::performTrackCommand (int commandID)
    {
        AppContext::get().commandManager.invokeDirectly (commandID, true);
    }

    //==============================================================================
    /** Audio > Buffer Size: runs the device at that size and says what it ended up with. */
    static void applyBufferSize (int samples)
    {
        auto& ctx = AppContext::get();
        auto& adm = ctx.engine().getDeviceManager().deviceManager;

        auto say = [&ctx] (const juce::String& message)
        {
            juce::Logger::writeToLog ("Audio device: " + message);

            if (ctx.postStatus)
                ctx.postStatus (message);
        };

        if (auto error = AudioDeviceSetup::setBufferSize (adm, ctx.settings, samples); error.isNotEmpty())
        {
            say ("Couldn't change the buffer size to " + juce::String (samples) + " samples: " + error);
            return;
        }

        auto message = "Buffer size " + juce::String (samples) + " samples: " + AudioDeviceSetup::describeCurrentDevice (ctx.engine());

        if (auto* device = adm.getCurrentAudioDevice(); device != nullptr && device->getCurrentBufferSizeSamples() != samples)
            message += ". The audio server kept " + juce::String (device->getCurrentBufferSizeSamples())
                       + " samples: another program may need that size.";

        say (message);
    }

    juce::StringArray MainComponent::getMenuBarNames()
    {
        return { "File", "Edit", "Transport", "Track", "View", "Audio", "Plugins" };
    }

    juce::PopupMenu MainComponent::getMenuForIndex (int index, const juce::String&)
    {
        auto& ctx = AppContext::get();
        auto* cm = &ctx.commandManager;
        juce::PopupMenu m;

        auto add = [&m, cm] (std::initializer_list<juce::CommandID> ids)
        {
            for (auto id : ids)
            {
                if (id == 0) m.addSeparator();
                else         m.addCommandItem (cm, id);
            }
        };

        if (index == 0)
        {
            add ({ CommandIDs::newProject });
            m.addSubMenu ("New from Template", createTemplatesMenu());
            add ({ CommandIDs::openProject });

            juce::PopupMenu recent;
            for (auto& path : ctx.settings.getRecentProjects())
                recent.addItem (path, [this, path] { confirmDiscardOrSave ([this, path] (bool ok) { if (ok) openProjectChecked (juce::File (path)); }); });

            m.addSubMenu ("Open Recent", recent, recent.getNumItems() > 0);
            add ({ 0, CommandIDs::saveProject, CommandIDs::saveProjectAs, CommandIDs::saveNewVersion });
            m.addSubMenu ("Versions", createVersionsMenu(), getSession() != nullptr);
            add ({ CommandIDs::saveAsTemplate, CommandIDs::revealProjectFolder, CommandIDs::locateMissingFiles,
                   0, CommandIDs::importAudio, CommandIDs::importMidi, CommandIDs::importDawProject, CommandIDs::importCubaseProject,
                   0, CommandIDs::exportMixdown, CommandIDs::exportStems, CommandIDs::exportMidi, CommandIDs::exportDawProject,
                   0, CommandIDs::showPreferences,
                   0, juce::StandardApplicationCommandIDs::quit });
        }
        else if (index == 1)
        {
            add ({ CommandIDs::undo, CommandIDs::redo, 0,
                   CommandIDs::deleteSelection, CommandIDs::duplicate, CommandIDs::splitAtCursor, CommandIDs::muteClips, 0,
                   CommandIDs::deleteRangeCloseGap, CommandIDs::nudgeLeft, CommandIDs::nudgeRight, 0,
                   CommandIDs::crossfadeClips, CommandIDs::toggleClipLoop, CommandIDs::resetClipGain, 0 });

            juce::PopupMenu takes;
            for (auto id : { CommandIDs::nextTake, CommandIDs::prevTake, CommandIDs::toggleTakeLanes,
                             CommandIDs::unpackTakes, CommandIDs::deleteUnusedTakes, CommandIDs::flattenTakes })
                takes.addCommandItem (cm, id);
            m.addSubMenu ("Takes", takes);

            add ({ 0, CommandIDs::addSection, 0,
                   CommandIDs::selectAll, CommandIDs::deselectAll, 0,
                   CommandIDs::toggleSnap, CommandIDs::gridFiner, CommandIDs::gridCoarser });

            juce::PopupMenu tools;
            for (auto id : { CommandIDs::toolSelect, CommandIDs::toolRange, CommandIDs::toolSplit,
                             CommandIDs::toolDraw, CommandIDs::toolErase, CommandIDs::toolMute })
                tools.addCommandItem (cm, id);
            m.addSubMenu ("Tools", tools);
        }
        else if (index == 2)
        {
            add ({ CommandIDs::playStop, CommandIDs::stop, CommandIDs::record, CommandIDs::abortRecording, 0,
                   CommandIDs::returnToStart, CommandIDs::gotoEnd, 0,
                   CommandIDs::addMarker, CommandIDs::prevMarker, CommandIDs::nextMarker, 0,
                   CommandIDs::toggleLoop, CommandIDs::setLoopToSelection, CommandIDs::togglePunch, 0,
                   CommandIDs::toggleClick, CommandIDs::metronomeSettings, CommandIDs::toggleCountIn, CommandIDs::toggleFollowPlayhead, CommandIDs::toggleReturnOnStop });
        }
        else if (index == 3)
        {
            add ({ CommandIDs::addAudioTrack, CommandIDs::addStereoAudioTrack, CommandIDs::addInstrumentTrack, CommandIDs::addFxTrack,
                   CommandIDs::addGroupTrack, CommandIDs::addFolderTrack });

            if (auto* s = getSession())
            {
                auto* selected = arrangeView != nullptr ? arrangeView->getFirstSelectedTrack() : nullptr;
                m.addSubMenu ("Insert Track Preset", TemplateDialogs::createInsertTrackPresetMenu (s->getEdit(), selected, &s->getSelectionManager()));
                m.addItem ("Save Track as Preset...", selected != nullptr, false, [this, t = te::Track::Ptr (selected)]
                {
                    if (t != nullptr)
                        TemplateDialogs::saveTrackPreset (this, *t);
                });
            }

            add ({ 0, CommandIDs::duplicateTrack, CommandIDs::deleteTrack, CommandIDs::moveTrackUp, CommandIDs::moveTrackDown, 0,
                   CommandIDs::toggleArm, CommandIDs::toggleMute, CommandIDs::toggleSolo, 0,
                   CommandIDs::groupSelectedTracks, CommandIDs::toggleGroupEdit });
        }
        else if (index == 4)
        {
            add ({ CommandIDs::toggleInspector, CommandIDs::toggleEditor, CommandIDs::toggleMixer, CommandIDs::toggleNotes, CommandIDs::toggleAutomation,
                   CommandIDs::toggleArranger, CommandIDs::toggleSpectrum, 0,
                   CommandIDs::zoomIn, CommandIDs::zoomOut, CommandIDs::zoomToFit, 0,
                   CommandIDs::zoomInVertical, CommandIDs::zoomOutVertical });
        }
        else if (index == 5)
        {
            add ({ CommandIDs::showAudioSettings });

            // Buffer size: smaller is less latency and more CPU. The device runs again at once.
            auto& adm = ctx.engine().getDeviceManager().deviceManager;
            const auto choices = AudioDeviceSetup::getBufferSizeChoices (adm);
            const double rate = adm.getCurrentAudioDevice() != nullptr ? adm.getCurrentAudioDevice()->getCurrentSampleRate() : 48000.0;

            juce::PopupMenu sizes;

            for (auto& c : choices)
            {
                const auto label = juce::String (c.samples) + " samples  (" + juce::String (c.samples * 1000.0 / juce::jmax (1.0, rate), 1) + " ms)";
                sizes.addItem (label, c.available, c.current, [samples = c.samples] { applyBufferSize (samples); });
            }

            m.addSubMenu ("Buffer Size", sizes, ! choices.empty());
            add ({ CommandIDs::reconnectAudioDevice });

            // What the driver reports for the open device (PipeWire: the latency of the ports). Not a measurement:
            // converters and cables aren't in it unless the driver counts them.
            if (auto* device = adm.getCurrentAudioDevice())
            {
                const int in = device->getInputLatencyInSamples(), out = device->getOutputLatencyInSamples();

                m.addSeparator();
                m.addSectionHeader ("Latency reported by the device");
                m.addItem ("Input:  " + AudioDeviceSetup::latencyText (in, rate), false, false, std::function<void()>());
                m.addItem ("Output:  " + AudioDeviceSetup::latencyText (out, rate), false, false, std::function<void()>());
                m.addItem ("Round trip:  " + AudioDeviceSetup::latencyText (in > 0 && out > 0 ? in + out : 0, rate), false, false, std::function<void()>());
            }
        }
        else if (index == 6)
        {
            add ({ CommandIDs::showPluginManager, 0, CommandIDs::openPluginFromFile, 0, CommandIDs::checkPluginUpdates });
        }

        return m;
    }
}
