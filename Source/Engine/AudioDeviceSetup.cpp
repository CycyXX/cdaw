#include "AudioDeviceSetup.h"
#include "../App/AppSettings.h"
#include "Shared/LookAndFeel/Palette.h"

#if JUCE_LINUX
 #include <cstdlib>
 #include <dlfcn.h>
 #include <jack/jack.h>
#endif

namespace cdaw::AudioDeviceSetup
{
    static constexpr const char* asioDefaultAppliedKey = "asioDefaultApplied";
    static constexpr const char* jackDefaultAppliedKey = "jackDefaultApplied";
    static constexpr const char* preferredDeviceKey = "preferredAudioDevice";

   #if JUCE_WINDOWS
    /** 0 = preferred hardware, 1 = other hardware, -1 = never pick automatically.
        Generic wrapper drivers (e.g. Steinberg's "Generic Low Latency ASIO Driver")
        crash some systems when opened, so they are only used if the user picks them. */
    static int rankAsioDriver (const juce::String& name)
    {
        if (name.containsIgnoreCase ("Yamaha Steinberg USB"))  return 0;
        if (name.containsIgnoreCase ("Generic Low Latency"))   return -1;
        if (name.containsIgnoreCase ("built-in"))              return -1;
        if (name.containsIgnoreCase ("ASIO4ALL"))              return -1;
        if (name.containsIgnoreCase ("FlexASIO"))              return -1;
        return 1;
    }
   #endif

    /** Whether opening a device again with another sample rate or buffer size could work after this
        error. Not when the driver is busy (in use by another program), missing or unplugged; each
        further attempt on such a driver is one more call that can block (the Yamaha Steinberg USB
        driver has hung CDAW's start while Cubase held it). */
    static bool otherSettingsMightHelp (const juce::String& error)
    {
        return error.containsIgnoreCase ("rate") || error.containsIgnoreCase ("buffer") || error.containsIgnoreCase ("size");
    }

   #if JUCE_LINUX
    /** Sound servers show up under these ALSA names; "hw:" and "plughw:" devices don't. */
    static bool isSoundServerDevice (const juce::String& name)
    {
        return name.containsIgnoreCase ("PipeWire") || name.containsIgnoreCase ("PulseAudio")
            || name.containsIgnoreCase ("Default ALSA");
    }
   #endif

    void limitSoundServerChannels (juce::XmlElement& setup)
    {
       #if JUCE_LINUX
        if (setup.getStringAttribute ("deviceType") != "ALSA")
            return;

        if (setup.hasAttribute ("audioDeviceInChans") || setup.hasAttribute ("audioDeviceOutChans"))
            return;

        if (! isSoundServerDevice (setup.getStringAttribute ("audioOutputDeviceName"))
            && ! isSoundServerDevice (setup.getStringAttribute ("audioInputDeviceName")))
            return;

        setup.setAttribute ("audioDeviceInChans", "11111111");
        setup.setAttribute ("audioDeviceOutChans", "11111111");
       #else
        juce::ignoreUnused (setup);
       #endif
    }

    /** The client with the most ports in a list of "client:port" names, the first on a tie; "" if none. */
    static juce::String busiestClient (const juce::StringArray& ports)
    {
        juce::StringArray clients;
        juce::Array<int> counts;

        for (auto& port : ports)
        {
            auto client = port.upToFirstOccurrenceOf (":", false, false);

            if (client.isEmpty())
                continue;

            if (auto i = clients.indexOf (client); i >= 0)
            {
                ++counts.getReference (i);
            }
            else
            {
                clients.add (client);
                counts.add (1);
            }
        }

        int best = -1;

        for (int i = 0; i < clients.size(); ++i)
            if (best < 0 || counts[i] > counts[best])
                best = i;

        return best >= 0 ? clients[best] : juce::String();
    }

    std::optional<JackInterface> pickJackInterface (const juce::StringArray& playbackPorts, const juce::StringArray& capturePorts)
    {
        JackInterface result;
        result.output = busiestClient (playbackPorts);

        if (result.output.isEmpty())
            return std::nullopt;

        const bool outputCanRecord = std::any_of (capturePorts.begin(), capturePorts.end(), [&] (const juce::String& port)
                                                  { return port.startsWith (result.output + ":"); });

        result.input = outputCanRecord ? result.output : busiestClient (capturePorts);
        return result;
    }

    juce::String latencyText (int samples, double sampleRate)
    {
        if (samples <= 0)
            return "not reported";

        if (sampleRate <= 0.0)
            return juce::String (samples) + " samples";

        return juce::String (samples * 1000.0 / sampleRate, 1) + " ms (" + juce::String (samples) + " samples)";
    }

    juce::String pipewireQuantum (int samples, double sampleRate)
    {
        return juce::String (samples) + "/" + juce::String (juce::roundToInt (sampleRate > 0.0 ? sampleRate : 48000.0));
    }

    void requestJackBufferSize (int samples, double sampleRate, bool overrideEnvironment)
    {
       #if JUCE_LINUX
        if (samples > 0)
            ::setenv ("PIPEWIRE_QUANTUM", pipewireQuantum (samples, sampleRate).toRawUTF8(), overrideEnvironment ? 1 : 0);
       #else
        juce::ignoreUnused (samples, sampleRate, overrideEnvironment);
       #endif
    }

    std::vector<BufferSizeChoice> bufferSizeChoices (const juce::Array<int>& deviceSizes, int currentSize, bool serverChoosesSize)
    {
        std::vector<BufferSizeChoice> choices;

        for (int samples : { 32, 64, 128, 256, 512, 1024, 2048 })
            choices.push_back ({ samples, serverChoosesSize || deviceSizes.contains (samples), samples == currentSize });

        if (currentSize > 0 && std::none_of (choices.begin(), choices.end(), [&] (auto& c) { return c.samples == currentSize; }))
        {
            choices.push_back ({ currentSize, true, true });
            std::sort (choices.begin(), choices.end(), [] (auto& a, auto& b) { return a.samples < b.samples; });
        }

        return choices;
    }

    std::vector<BufferSizeChoice> getBufferSizeChoices (juce::AudioDeviceManager& adm)
    {
        auto* device = adm.getCurrentAudioDevice();

        if (device == nullptr)
            return {};

        return bufferSizeChoices (device->getAvailableBufferSizes(), device->getCurrentBufferSizeSamples(),
                                  device->getTypeName() == "JACK");
    }

    std::optional<JackInterface> findJackInterface()
    {
       #if JUCE_LINUX
        // libjack is loaded the way JUCE loads it: CDAW doesn't need it to start. On a current distribution
        // it is PipeWire's JACK layer.
        void* lib = dlopen ("libjack.so.0", RTLD_LAZY);

        if (lib == nullptr)
            lib = dlopen ("libjack.so", RTLD_LAZY);

        if (lib == nullptr)
            return std::nullopt;

        using OpenFn  = jack_client_t* (*) (const char*, jack_options_t, jack_status_t*, ...);
        using PortsFn = const char** (*) (jack_client_t*, const char*, const char*, unsigned long);
        using FreeFn  = void (*) (void*);
        using CloseFn = int (*) (jack_client_t*);

        auto openClient  = reinterpret_cast<OpenFn>  (dlsym (lib, "jack_client_open"));
        auto getPorts    = reinterpret_cast<PortsFn> (dlsym (lib, "jack_get_ports"));
        auto freePorts   = reinterpret_cast<FreeFn>  (dlsym (lib, "jack_free"));
        auto closeClient = reinterpret_cast<CloseFn> (dlsym (lib, "jack_client_close"));

        if (openClient == nullptr || getPorts == nullptr || freePorts == nullptr || closeClient == nullptr)
            return std::nullopt;

        jack_status_t status {};
        auto* client = openClient ("CDAW scan", JackNoStartServer, &status);

        if (client == nullptr)
            return std::nullopt;

        auto physicalPorts = [&] (unsigned long direction)
        {
            juce::StringArray names;

            if (auto** ports = getPorts (client, nullptr, JACK_DEFAULT_AUDIO_TYPE, JackPortIsPhysical | direction))
            {
                for (int i = 0; ports[i] != nullptr; ++i)
                    names.add (juce::CharPointer_UTF8 (ports[i]));

                freePorts (ports);
            }

            return names;
        };

        // A port that takes audio in is somewhere to play to, and one that gives audio out is something to record.
        const auto playback = physicalPorts (JackPortIsInput);
        const auto capture = physicalPorts (JackPortIsOutput);
        closeClient (client);

        return pickJackInterface (playback, capture);
       #else
        return std::nullopt;
       #endif
    }

    /** Opens exactly the named device. Uses an XML state because
        AudioDeviceManager::setCurrentAudioDeviceType() first opens the type's default
        device, which for ASIO is the first registered driver (often a generic one).
        Returns the error ("" when it opened). */
    static juce::String tryOpenWith (juce::AudioDeviceManager& adm, const juce::String& typeName, const juce::String& deviceName,
                                     const juce::String& inputName, double rate, int bufferSize,
                                     const juce::XmlElement* channelsFrom = nullptr)
    {
        juce::XmlElement xml ("DEVICESETUP");
        xml.setAttribute ("deviceType", typeName);
        xml.setAttribute ("audioOutputDeviceName", deviceName);
        xml.setAttribute ("audioInputDeviceName", inputName);

        if (rate > 0)        xml.setAttribute ("audioDeviceRate", rate);
        if (bufferSize > 0)  xml.setAttribute ("audioDeviceBufferSize", bufferSize);

        // The channels of a device the user set up in the audio settings.
        if (channelsFrom != nullptr)
            for (auto* attribute : { "audioDeviceInChans", "audioDeviceOutChans" })
                if (channelsFrom->hasAttribute (attribute))
                    xml.setAttribute (attribute, channelsFrom->getStringAttribute (attribute));

        limitSoundServerChannels (xml);

        // JACK has no buffer size to set: the client asks PipeWire for one when it opens.
        if (typeName == "JACK")
            requestJackBufferSize (bufferSize, rate, true);

        auto error = adm.initialise (te::DeviceManager::defaultNumChannelsToOpen,
                                     te::DeviceManager::defaultNumChannelsToOpen,
                                     &xml, false);

        if (error.isEmpty() && adm.getCurrentAudioDevice() != nullptr)
            return {};

        if (error.isEmpty())
            error = "no device";

        juce::Logger::writeToLog ("  " + typeName + " / " + deviceName + " @ " + juce::String (rate) + " Hz, "
                                  + juce::String (bufferSize) + " smp: " + error);
        adm.closeAudioDevice();
        return error;
    }

    /** Opens exactly the named device: 48 kHz / 128 first, then the driver's own preferred
        settings, unless the driver refuses outright. Devices that failed go into `failed`, and
        devices already in it aren't tried again. */
    static bool tryOpen (juce::AudioDeviceManager& adm, const juce::String& typeName, const juce::String& deviceName,
                         juce::StringArray& failed, std::optional<juce::String> inputName = {})
    {
        if (failed.contains (typeName + "/" + deviceName))
            return false;

        juce::Logger::writeToLog ("Trying audio device: " + typeName + " / " + deviceName);
        auto in = inputName.value_or (deviceName);

        for (auto [rate, block] : std::initializer_list<std::pair<double, int>> { { 48000.0, 128 }, { 48000.0, 0 }, { 0.0, 0 } })
        {
            auto error = tryOpenWith (adm, typeName, deviceName, in, rate, block);

            if (error.isEmpty())
                return true;

            if (! otherSettingsMightHelp (error))
                break;
        }

        failed.add (typeName + "/" + deviceName);
        return false;
    }

    static juce::String getDefaultDeviceName (juce::AudioDeviceManager& adm, const juce::String& typeName, bool input = false)
    {
        for (auto* type : adm.getAvailableDeviceTypes())
        {
            if (type->getTypeName() == typeName)
            {
                type->scanForDevices();
                auto names = type->getDeviceNames (input);
                return names[juce::jmax (0, type->getDefaultDeviceIndex (input))];
            }
        }

        return {};
    }

    /** The wave device list is rebuilt asynchronously after the device opens, so wait
        for it, then split inputs into mono channels ("In 1", "In 2", ...) which suit
        guitar and mic tracking. Outputs stay stereo pairs. */
    static void applyMonoInputLayoutWhenReady (te::Engine& engine, int attempt)
    {
        auto& dm = engine.getDeviceManager();
        dm.dispatchPendingUpdates();

        if (dm.getNumWaveInDevices() == 0 && attempt < 40)
        {
            juce::Timer::callAfterDelay (250, [&engine, attempt] { applyMonoInputLayoutWhenReady (engine, attempt + 1); });
            return;
        }

        dm.setAllWaveInputsToNumChannels (1);
        dm.setAllWaveOutputsToNumChannels (2);
        dm.saveSettings();
        juce::Logger::writeToLog ("Inputs set to mono: " + juce::String (dm.getNumWaveInDevices()) + " input(s)");
    }

    std::unique_ptr<juce::XmlElement> describeOpenDevice (juce::AudioDeviceManager& adm)
    {
        auto* device = adm.getCurrentAudioDevice();
        if (device == nullptr)
            return {};

        auto setup = adm.getAudioDeviceSetup();
        auto xml = std::make_unique<juce::XmlElement> ("DEVICESETUP");
        xml->setAttribute ("deviceType", device->getTypeName());
        xml->setAttribute ("audioOutputDeviceName", setup.outputDeviceName);
        xml->setAttribute ("audioInputDeviceName", setup.inputDeviceName);
        xml->setAttribute ("audioDeviceRate", setup.sampleRate);
        xml->setAttribute ("audioDeviceBufferSize", setup.bufferSize);

        // The channels the user chose, as JUCE saves them: without them a reopen would take the default (all).
        if (! setup.useDefaultInputChannels)
            xml->setAttribute ("audioDeviceInChans", setup.inputChannels.toString (2));

        if (! setup.useDefaultOutputChannels)
            xml->setAttribute ("audioDeviceOutChans", setup.outputChannels.toString (2));

        return xml;
    }

    bool isOpen (juce::AudioDeviceManager& adm, const juce::XmlElement& setup)
    {
        auto* device = adm.getCurrentAudioDevice();
        return device != nullptr
            && device->getTypeName() == setup.getStringAttribute ("deviceType")
            && adm.getAudioDeviceSetup().outputDeviceName == setup.getStringAttribute ("audioOutputDeviceName");
    }

    static juce::String nameOf (const juce::XmlElement& setup)
    {
        auto name = setup.getStringAttribute ("audioOutputDeviceName");
        return name.isNotEmpty() ? name : setup.getStringAttribute ("audioInputDeviceName");
    }

    std::unique_ptr<juce::XmlElement> getPreferredDevice (AppSettings& settings)
    {
        return settings.getXml (preferredDeviceKey);
    }

    bool openPreferred (juce::AudioDeviceManager& adm, const juce::XmlElement& preferred, juce::StringArray& failed)
    {
        auto type = preferred.getStringAttribute ("deviceType");
        auto out = preferred.getStringAttribute ("audioOutputDeviceName");
        auto in = preferred.getStringAttribute ("audioInputDeviceName");

        if (failed.contains (type + "/" + out))
            return false;

        auto error = tryOpenWith (adm, type, out, in, preferred.getDoubleAttribute ("audioDeviceRate"),
                                  preferred.getIntAttribute ("audioDeviceBufferSize"), &preferred);

        if (error.isEmpty())
            return true;

        if (otherSettingsMightHelp (error))
            return tryOpen (adm, type, out, failed, in);

        failed.add (type + "/" + out);
        return false;
    }

   #if JUCE_WINDOWS
    bool openStandIn (juce::AudioDeviceManager& adm, juce::StringArray& failed)
    {
        for (auto* type : adm.getAvailableDeviceTypes())
        {
            if (type->getTypeName() != "ASIO")
                continue;

            type->scanForDevices();
            auto names = type->getDeviceNames();

            std::stable_sort (names.begin(), names.end(), [] (const juce::String& a, const juce::String& b)
                              { return rankAsioDriver (a) < rankAsioDriver (b); });

            for (auto& name : names)
                if (rankAsioDriver (name) >= 0 && tryOpen (adm, "ASIO", name, failed))
                    return true;
        }

        return tryOpen (adm, "Windows Audio", getDefaultDeviceName (adm, "Windows Audio"), failed,
                        getDefaultDeviceName (adm, "Windows Audio", true));
    }
   #else
    /** Linux and macOS have no driver zoo to choose from: the system's own audio route is the stand-in.
        On Linux that's the audio interface through JACK (PipeWire's JACK layer; JUCE's JACK type lists
        clients, not sound cards, so findJackInterface() picks the right one), because it runs in the sound
        server's realtime thread. Without JACK, the ALSA devices PipeWire (or PulseAudio) provides, "pipewire"
        first, then "default", then whatever ALSA lists first: JUCE's ALSA device runs on one ordinary thread
        with a single period of headroom, which drops out under a heavy plugin load. On macOS it's
        CoreAudio's default device. */
    bool openStandIn (juce::AudioDeviceManager& adm, juce::StringArray& failed)
    {
       #if JUCE_LINUX
        if (auto jack = findJackInterface())
            if (tryOpen (adm, "JACK", jack->output, failed, jack->input))
                return true;
       #endif

        for (const char* typeName : { "ALSA", "CoreAudio" })
        {
            for (auto* type : adm.getAvailableDeviceTypes())
            {
                if (type->getTypeName() != typeName)
                    continue;

                type->scanForDevices();
                auto outputs = type->getDeviceNames (false);
                auto inputs = type->getDeviceNames (true);

                juce::StringArray candidates;

                for (const char* preferred : { "pipewire", "default" })
                    for (auto& name : outputs)
                        if (name.equalsIgnoreCase (preferred))
                            candidates.addIfNotAlreadyThere (name);

                if (auto fallback = getDefaultDeviceName (adm, typeName); fallback.isNotEmpty())
                    candidates.addIfNotAlreadyThere (fallback);

                for (auto& name : candidates)
                {
                    auto input = inputs.contains (name) ? name : getDefaultDeviceName (adm, typeName, true);

                    if (tryOpen (adm, typeName, name, failed, input))
                        return true;
                }
            }
        }

        return false;
    }
   #endif

    // Message thread only. The device change a pick causes arrives asynchronously, possibly just
    // after the settings closed: they count as showing for a moment longer.
    static int settingsShowing = 0;
    static double settingsClosedAt = -100.0;

    ScopedSettingsShowing::ScopedSettingsShowing()      { ++settingsShowing; }

    ScopedSettingsShowing::~ScopedSettingsShowing()
    {
        --settingsShowing;
        settingsClosedAt = juce::Time::getMillisecondCounterHiRes() / 1000.0;
    }

    bool areSettingsShowing()
    {
        return settingsShowing > 0 || juce::Time::getMillisecondCounterHiRes() / 1000.0 - settingsClosedAt < 2.0;
    }

    juce::String setBufferSize (juce::AudioDeviceManager& adm, AppSettings& settings, int samples)
    {
        auto* device = adm.getCurrentAudioDevice();

        if (device == nullptr)
            return "No audio device is open.";

        auto setup = adm.getAudioDeviceSetup();

        if (device->getTypeName() == "JACK")
            requestJackBufferSize (samples, device->getCurrentSampleRate(), true);

        setup.bufferSize = samples;
        auto error = adm.setAudioDeviceSetup (setup, true);

        if (error.isEmpty())
        {
            // The chosen device keeps the size for the next start (a stand-in's size isn't a choice).
            if (auto preferred = getPreferredDevice (settings); preferred != nullptr && isOpen (adm, *preferred))
            {
                preferred->setAttribute ("audioDeviceBufferSize", samples);
                settings.setXml (preferredDeviceKey, preferred.get());
            }
        }

        return error;
    }

    juce::String ensureDefaultDevice (te::Engine& engine, AppSettings& settings)
    {
        auto& dm = engine.getDeviceManager();
        auto& adm = dm.deviceManager;

        const bool firstRun = ! settings.getBool (asioDefaultAppliedKey, false);

        // The device the user chose. Tracktion saves whatever device is open, including a
        // stand-in opened because the chosen one was busy or unplugged, so CDAW keeps its own
        // record. The first time, that is what Tracktion had saved.
        auto preferred = settings.getXml (preferredDeviceKey);

        if (preferred == nullptr && ! firstRun)
        {
            if (auto saved = engine.getPropertyStorage().getXmlProperty (te::SettingID::audio_device_setup);
                saved != nullptr && nameOf (*saved).isNotEmpty())
            {
                preferred = std::move (saved);
                settings.setXml (preferredDeviceKey, preferred.get());
            }
        }

        juce::StringArray failed;     // devices that wouldn't open this time: not tried again

        // The chosen device may have failed when the engine started (e.g. Cubase had it), or the
        // last start had to use a stand-in: try it again first.
        if (preferred != nullptr && ! isOpen (adm, *preferred))
        {
            juce::Logger::writeToLog ("Trying the chosen audio device again: " + preferred->getStringAttribute ("deviceType")
                                      + " / " + nameOf (*preferred));
            openPreferred (adm, *preferred, failed);
        }

        if (firstRun || adm.getCurrentAudioDevice() == nullptr)
        {
            const bool opened = openStandIn (adm, failed);

            if (opened && firstRun)
            {
                settings.setBool (asioDefaultAppliedKey, true);
                applyMonoInputLayoutWhenReady (engine, 0);
            }
        }

       #if JUCE_LINUX
        // Earlier versions chose the sound server's ALSA device, which drops out under a heavy plugin load
        // (see openStandIn). Move that choice to JACK once; a later choice of ALSA in the audio settings
        // stays. Not marked done while JACK is out of reach, so a start before PipeWire is up tries again.
        if (! settings.getBool (jackDefaultAppliedKey, false))
        {
            if (auto jack = findJackInterface())
            {
                settings.setBool (jackDefaultAppliedKey, true);

                if (preferred != nullptr && preferred->getStringAttribute ("deviceType") == "ALSA"
                    && isSoundServerDevice (nameOf (*preferred)))
                {
                    const auto from = nameOf (*preferred);

                    if (tryOpen (adm, "JACK", jack->output, failed, jack->input))
                    {
                        preferred = describeOpenDevice (adm);
                        settings.setXml (preferredDeviceKey, preferred.get());
                        applyMonoInputLayoutWhenReady (engine, 0);
                        juce::Logger::writeToLog ("Audio device: moved from " + from + " to JACK: " + jack->output);
                    }
                    else if (adm.getCurrentAudioDevice() == nullptr && ! openPreferred (adm, *preferred, failed))
                    {
                        openStandIn (adm, failed);      // tryOpen closed the ALSA device that was running
                    }
                }
            }
        }
       #endif

        auto status = describeCurrentDevice (engine);

        if (preferred == nullptr)
        {
            // Nothing chosen yet: what opened now is the choice.
            if (auto open = describeOpenDevice (adm))
                settings.setXml (preferredDeviceKey, open.get());
        }
        else if (! isOpen (adm, *preferred))
        {
            status = nameOf (*preferred) + " could not be opened (in use by another program, or not connected). Using "
                     + status + " for now; CDAW switches back when it's available.";
        }

        juce::Logger::writeToLog ("Audio device: " + status);
        return status;
    }

    //==============================================================================
    PreferredDeviceTracker::PreferredDeviceTracker (juce::AudioDeviceManager& m, std::function<void (const juce::XmlElement&)> rememberFn)
        : adm (m), remember (std::move (rememberFn))
    {
        adm.addChangeListener (this);
    }

    PreferredDeviceTracker::~PreferredDeviceTracker()
    {
        adm.removeChangeListener (this);
    }

    void PreferredDeviceTracker::changeListenerCallback (juce::ChangeBroadcaster*)
    {
        // Only a device picked in the device settings is a choice. Devices opened otherwise
        // (stand-ins at startup or by the AudioDeviceMonitor, or JUCE's own fallback when a
        // Windows Audio / PipeWire device disappears) never replace it.
        if (! areSettingsShowing())
            return;

        if (auto open = describeOpenDevice (adm))
            remember (*open);
    }

    std::unique_ptr<PreferredDeviceTracker> trackPreferredDevice (te::Engine& engine, AppSettings& settings)
    {
        return std::make_unique<PreferredDeviceTracker> (engine.getDeviceManager().deviceManager,
                                                         [&settings] (const juce::XmlElement& xml) { settings.setXml (preferredDeviceKey, &xml); });
    }

    juce::String describeCurrentDevice (te::Engine& engine)
    {
        auto& adm = engine.getDeviceManager().deviceManager;

        if (auto* device = adm.getCurrentAudioDevice())
        {
            auto rate = device->getCurrentSampleRate();
            auto block = device->getCurrentBufferSizeSamples();
            auto latencyMs = (device->getInputLatencyInSamples() + device->getOutputLatencyInSamples()) * 1000.0 / juce::jmax (1.0, rate);

            return device->getTypeName() + ": " + device->getName()
                   + "   " + juce::String (rate / 1000.0, 1) + " kHz"
                   + "   " + juce::String (block) + " smp"
                   + "   RTL " + juce::String (latencyMs, 1) + " ms";
        }

        return "No audio device";
    }

    void showAudioSettings (te::Engine& engine)
    {
        struct Selector : public juce::AudioDeviceSelectorComponent
        {
            using juce::AudioDeviceSelectorComponent::AudioDeviceSelectorComponent;
            ScopedSettingsShowing showing;
        };

        auto* selector = new Selector (engine.getDeviceManager().deviceManager,
                                       0, 64, 0, 64,
                                       false, false, false, false);
        selector->setSize (520, 460);

        juce::DialogWindow::LaunchOptions o;
        o.dialogTitle = "Audio Settings";
        o.dialogBackgroundColour = Palette::panelBackground;
        o.content.setOwned (selector);
        o.useNativeTitleBar = true;
        o.resizable = true;
        o.launchAsync();
    }
}
