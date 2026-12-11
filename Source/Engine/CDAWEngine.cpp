#include "CDAWEngine.h"
#include "PluginWindow.h"
#include "AudioDeviceSetup.h"
#include "SafeAsioType.h"
#include "../Plugins/BuiltInPlugins.h"
#include "../App/AppSettings.h"

namespace cdaw
{
    //==============================================================================
    CDAWEngineBehaviour::CDAWEngineBehaviour (AppSettings& s) : settings (s) {}

    te::EditLimits CDAWEngineBehaviour::getEditLimits()
    {
        te::EditLimits limits;
        limits.maxNumTracks = 512;
        limits.maxClipsInTrack = 5000;
        limits.maxPluginsOnClip = 8;
        limits.maxPluginsOnTrack = 40;
        limits.maxNumMasterPlugins = 16;
        return limits;
    }

    int CDAWEngineBehaviour::getMiddleCOctave()
    {
        // Cubase / Yamaha convention: middle C (MIDI 60) is C3.
        return settings.getInt (SettingKeys::middleCOctave, 3);
    }

    void CDAWEngineBehaviour::setMiddleCOctave (int octave)
    {
        settings.setInt (SettingKeys::middleCOctave, octave);
    }

    juce::File CDAWEngineBehaviour::getFileForNewAudioRecording (te::Track& track, const juce::String& ext)
    {
        auto editFile = track.edit.editFileRetriever ? track.edit.editFileRetriever() : juce::File();
        auto folder = editFile != juce::File() ? editFile.getParentDirectory().getChildFile ("Audio")
                                               : settings.getProjectsFolder().getChildFile ("Unsaved Recordings");
        folder.createDirectory();

        auto trackName = juce::File::createLegalFileName (track.getName()).replaceCharacter (' ', '_');
        auto stamp = juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S");
        return folder.getNonexistentChildFile (trackName + "_" + stamp, ext.startsWithChar ('.') ? ext : "." + ext, false);
    }

    static juce::StringArray getDisabledList (AppSettings& s)
    {
        juce::StringArray list;
        list.addLines (s.getString (SettingKeys::disabledPlugins));
        list.removeEmptyStrings();
        return list;
    }

    bool CDAWEngineBehaviour::isPluginDisabled (const juce::String& pluginID)
    {
        return getDisabledList (settings).contains (pluginID);
    }

    void CDAWEngineBehaviour::setPluginDisabled (const juce::String& pluginID, bool shouldBeDisabled)
    {
        auto list = getDisabledList (settings);
        list.removeString (pluginID);

        if (shouldBeDisabled)
            list.add (pluginID);

        settings.setString (SettingKeys::disabledPlugins, list.joinIntoString ("\n"));
    }

    int CDAWEngineBehaviour::getNumberOfCPUsToUseForAudio()
    {
        // Developer override for measurements (CDAW_DEBUG_AUDIO_THREADS=<n>).
        if (auto n = juce::SystemStats::getEnvironmentVariable ("CDAW_DEBUG_AUDIO_THREADS", {}).getIntValue(); n > 0)
            return n;

        return juce::jmax (1, juce::SystemStats::getNumCpus() - 1);
    }

    bool CDAWEngineBehaviour::shouldLoadPlugin (te::ExternalPlugin& plugin)
    {
        const bool shouldLoad = te::EngineBehaviour::shouldLoadPlugin (plugin);

        if (shouldLoad && onLoadingPlugin)
            onLoadingPlugin (plugin.getName());

        return shouldLoad;
    }

    void CDAWEngineBehaviour::newClipCreated (te::Clip& clip, bool)
    {
        if (auto track = clip.getTrack())
            clip.setColour (track->getColour());
    }

    void CDAWEngineBehaviour::editHasBeenSaved (te::Edit&, juce::File file)
    {
        settings.addRecentProject (file);
    }

    te::EngineBehaviour::ControlSurfaces CDAWEngineBehaviour::getDesiredControlSurfaces()
    {
        ControlSurfaces cs;
        cs.mackieMCU = cs.mackieC4 = cs.iconProG2 = cs.tranzport = false;
        cs.alphaTrack = cs.remoteSL = cs.remoteSLCompact = cs.automap = false;
        return cs;
    }

    //==============================================================================
    juce::Array<te::Edit*> CDAWUIBehaviour::getAllOpenEdits()
    {
        juce::Array<te::Edit*> edits;

        if (auto e = getCurrentlyFocusedEdit())
            edits.add (e);

        return edits;
    }

    std::unique_ptr<juce::Component> CDAWUIBehaviour::createPluginWindow (te::PluginWindowState& pws)
    {
        if (auto ws = dynamic_cast<te::Plugin::WindowState*> (&pws))
            return PluginWindow::create (ws->plugin);

        return {};
    }

    void CDAWUIBehaviour::recreatePluginWindowContentAsync (te::Plugin& p)
    {
        if (auto w = dynamic_cast<PluginWindow*> (p.windowState->pluginWindow.get()))
            return w->recreateEditorAsync();

        UIBehaviour::recreatePluginWindowContentAsync (p);
    }

    void CDAWUIBehaviour::showInfoMessage (const juce::String& message)
    {
        juce::Logger::writeToLog ("Info: " + message);

        if (showMessage)
            showMessage (message);
    }

    void CDAWUIBehaviour::showWarningMessage (const juce::String& message)
    {
        juce::Logger::writeToLog ("Warning: " + message);

        if (showMessage)
            showMessage (message);
    }

    void CDAWUIBehaviour::runTaskWithProgressBar (te::ThreadPoolJobWithProgress& job)
    {
        struct Runner : public juce::ThreadWithProgressWindow
        {
            explicit Runner (te::ThreadPoolJobWithProgress& j)
                : ThreadWithProgressWindow (j.getJobName(), true, j.canCancel()), job (j) {}

            void run() override
            {
                while (! threadShouldExit())
                {
                    setProgress (job.getCurrentTaskProgress());

                    if (job.runJob() == juce::ThreadPoolJob::jobHasFinished)
                        break;
                }
            }

            te::ThreadPoolJobWithProgress& job;
        };

        Runner runner (job);
        runner.runThread();
    }

    //==============================================================================
    // Tracktion enables and opens every MIDI output it finds. Opening Windows' "Microsoft GS Wavetable
    // Synth" sometimes crashes inside AudioSes.dll (seen on Windows 11 build 26300, at first start, while
    // the ASIO interface changed sample rate). CDAW has its own instruments, so it's disabled, once per
    // GS synth: Tracktion saves "enabled" for every device itself, so a saved setting isn't the user's
    // choice, but whatever Settings says after this one-time step is.
    static void disableMicrosoftGSSynthByDefault (te::PropertyStorage& storage)
    {
       #if JUCE_WINDOWS
        auto& props = storage.getPropertiesFile();

        for (auto& info : juce::MidiOutput::getAvailableDevices())
        {
            if (! info.name.containsIgnoreCase ("Microsoft GS "))
                continue;

            const auto doneKey = "cdawDisabledByDefault_" + info.name;

            if (props.getBoolValue (doneKey))
                continue;

            auto n = storage.getXmlPropertyItem (te::SettingID::midiout, info.name);
            if (n == nullptr)
                n = std::make_unique<juce::XmlElement> ("SETTINGS");

            n->setAttribute ("enabled", false);
            storage.setXmlPropertyItem (te::SettingID::midiout, info.name, *n);
            props.setValue (doneKey, true);
            juce::Logger::writeToLog ("MIDI out disabled by default: " + info.name);
        }
       #else
        juce::ignoreUnused (storage);
       #endif
    }

    //==============================================================================
    CDAWEngine::CDAWEngine (AppSettings& s) : settings (s)
    {
        auto ui = std::make_unique<CDAWUIBehaviour>();
        uiBehaviour = ui.get();
        auto behaviour = std::make_unique<CDAWEngineBehaviour> (settings);
        engineBehaviour = behaviour.get();

        // Developer override for measurements (CDAW_DEBUG_POOL=<tracktion::graph::ThreadPoolStrategy>).
        if (auto pool = juce::SystemStats::getEnvironmentVariable ("CDAW_DEBUG_POOL", {}); pool.isNotEmpty())
            te::EditPlaybackContext::setThreadPoolStrategy (pool.getIntValue());

        engine = std::make_unique<te::Engine> (std::make_unique<te::PropertyStorage> ("CDAW"),
                                               std::move (ui),
                                               std::move (behaviour));

        // The buffer size chosen in the Audio menu, for a JACK device (PipeWire takes it from the client that opens).
        // A PIPEWIRE_QUANTUM the user set in the environment wins for this first open.
        if (auto chosen = AudioDeviceSetup::getPreferredDevice (settings);
            chosen != nullptr && chosen->getStringAttribute ("deviceType") == "JACK")
            AudioDeviceSetup::requestJackBufferSize (chosen->getIntAttribute ("audioDeviceBufferSize"),
                                                     chosen->getDoubleAttribute ("audioDeviceRate"), false);

        // Register filtered device types, then open the saved device (falling back safely).
        registerAudioDeviceTypes (engine->getDeviceManager().deviceManager);
        disableMicrosoftGSSynthByDefault (engine->getPropertyStorage());

        // CDAW has no retrospective audio recording. Tracktion would still keep 30 s of every input channel,
        // allocated inside the first audio callback (128 inputs: about 740 MB, which stalls the callback and makes
        // the device look stopped). 0 turns it off; raise it if retrospective recording is ever built.
        engine->getPropertyStorage().setProperty (te::SettingID::retrospectiveRecord, 0);

        // The device saved by an earlier run opens with every channel its driver offers unless it has a choice
        // of channels: on Linux a sound server offers 128 or more. Give it a limit before it opens.
        {
            auto& storage = engine->getPropertyStorage();

            if (auto saved = storage.getXmlProperty (te::SettingID::audio_device_setup))
            {
                const auto before = saved->toString();
                AudioDeviceSetup::limitSoundServerChannels (*saved);

                if (saved->toString() != before)
                    storage.setXmlProperty (te::SettingID::audio_device_setup, *saved);
            }
        }

        engine->getDeviceManager().initialise (te::DeviceManager::defaultNumChannelsToOpen,
                                               te::DeviceManager::defaultNumChannelsToOpen);

        auto& pm = engine->getPluginManager();
        pm.setUsesSeparateProcessForScanning (true);
        pm.createBuiltInType<te::ImpulseResponsePlugin>();
        pm.createBuiltInType<te::ToneGeneratorPlugin>();
        BuiltInPlugins::registerTypes (*engine);

        engine->getDeviceManager().addChangeListener (this);
        applyRecordingDefaults();

        // MP3 export: LAME is loaded at runtime, from next to the executable if it's there, and on Linux
        // from the system (the libmp3lame.so.0 of the distribution's LAME package).
       #if TRACKTION_ENABLE_LIBLAME
        {
            const auto libraryName = te::LibLameEncoderAudioFormat::getDefaultLibraryName();
            juce::StringArray candidates;
            candidates.add (juce::File::getSpecialLocation (juce::File::currentExecutableFile).getSiblingFile (libraryName).getFullPathName());

           #if JUCE_LINUX
            candidates.add (libraryName);
           #endif

            for (auto& candidate : candidates)
            {
                if (juce::File::isAbsolutePath (candidate) && ! juce::File (candidate).existsAsFile())
                    continue;

                auto forArray = std::make_unique<te::LibLameEncoderAudioFormat> (candidate);
                auto forAccess = std::make_unique<te::LibLameEncoderAudioFormat> (candidate);

                if (forArray->isLibraryLoaded() && forAccess->isLibraryLoaded())
                {
                    engine->getAudioFileFormatManager().addLameFormat (std::move (forArray), std::move (forAccess));
                    juce::Logger::writeToLog ("MP3 export enabled: " + candidate);
                    break;
                }
            }
        }
       #endif
    }

    CDAWEngine::~CDAWEngine()
    {
        engine->getDeviceManager().removeChangeListener (this);
        engine.reset();
    }

    void CDAWEngine::applyRecordingDefaults()
    {
        auto& dm = engine->getDeviceManager();
        auto wav = engine->getAudioFileFormatManager().getWavFormat()->getFormatName();
        auto replaceMode = te::WaveInputDevice::getMergeModes()[1];
        auto overlayMode = te::WaveInputDevice::getMergeModes()[0];
        auto depth = settings.getInt (SettingKeys::recordBitDepth, 24);
        auto offsetMs = settings.getDouble (SettingKeys::recordOffsetMs, 0.0);

        for (auto* in : dm.getWaveInputDevices())
        {
            if (in->isTrackDevice())
                continue;

            if (in->getOutputFormat() != wav)
                in->setOutputFormat (wav);

            if (in->getBitDepth() != depth && in->getAvailableBitDepths().contains (depth))
                in->setBitDepth (depth);

            // Keep "don't record" if the user chose it; otherwise replace (which mutes the old take
            // inside a punch range). ProjectSession makes the recording land as a take instead.
            if (in->getMergeMode() == overlayMode)
                in->setMergeMode (replaceMode);

            if (std::abs (in->getRecordAdjustmentMs() - offsetMs) > 0.001)
                in->setRecordAdjustmentMs (offsetMs);
        }

        // MIDI: 0 = overdub into the existing clip, 1 = replace, 2 = new take.
        auto midiMode = settings.getInt (SettingKeys::midiRecordMode, 2);

        for (auto& in : dm.getMidiInDevices())
        {
            in->mergeRecordings = midiMode == 0;
            in->replaceExistingClips = midiMode == 1;
        }
    }
}
