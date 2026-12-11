#pragma once

#include "../PCH.h"

namespace cdaw
{
    class AppSettings;

    namespace AudioDeviceSetup
    {
        /** Reopens the device the user chose if the engine couldn't (it may have been busy at
            the time). On first run (or when no device could be opened) picks a stand-in at 48 kHz /
            128 samples: on Windows ASIO, preferring hardware drivers such as "Yamaha Steinberg USB
            ASIO", then Windows Audio; on Linux the audio interface through JACK (PipeWire's JACK layer: its
            realtime thread, no extra buffering), else PipeWire's ALSA device; on macOS CoreAudio's default.
            On Linux, once, a saved choice of a sound server's ALSA device moves to JACK too (a later choice of
            ALSA in the audio settings is kept). A stand-in never replaces the chosen device. Returns a status line. */
        juce::String ensureDefaultDevice (te::Engine&, AppSettings&);

        /** Short description for the status bar, e.g. "ASIO: Yamaha Steinberg USB ASIO  48 kHz  128 smp". */
        juce::String describeCurrentDevice (te::Engine&);

        /** Opens the audio settings dialog (device, rate, buffer, channels, ASIO panel). */
        void showAudioSettings (te::Engine&);

        /** Linux: PipeWire's and PulseAudio's ALSA devices accept any channel count, so JUCE opens as many as
            Tracktion asks for (128 in, 128 out), each one a device, a meter and a mixer channel. When the setup
            names such a device and has no channel choice yet, it gets the first 8 inputs and outputs. A choice
            made in the audio settings (channel attributes present), hardware devices and other device types are
            left alone. Elsewhere it does nothing. */
        void limitSoundServerChannels (juce::XmlElement& setup);

        /** The JACK clients that stand for the audio interface: the one to play to and the one to record from. */
        struct JackInterface
        {
            juce::String output, input;     // JACK client names; input is empty if nothing can record
        };

        /** Picks the audio interface out of JACK's physical ports (names as "client:port"). Output: the client
            with the most playback ports, the first on a tie. Input: that client if it has capture ports, else the
            one with the most. None if there is nothing to play to. Pure, so it can be tested. */
        std::optional<JackInterface> pickJackInterface (const juce::StringArray& playbackPorts, const juce::StringArray& capturePorts);

        /** Linux: asks the JACK server (PipeWire's JACK layer, on current distributions) for its physical ports and
            picks the audio interface. None if there is no libjack, no server, or no interface. Never starts a server.
            Elsewhere it returns none. */
        std::optional<JackInterface> findJackInterface();

        /** One entry of the Audio > Buffer Size menu. */
        struct BufferSizeChoice
        {
            int samples = 0;
            bool available = false;     // the device or audio server can run at this size
            bool current = false;
        };

        /** The sizes the menu offers: 32 to 2048 samples, plus the current size if it isn't one of those (a
            driver may run at 480). `serverChoosesSize`: the audio server (PipeWire, through JACK) takes any size
            from its client, so all are available; otherwise only the sizes in `deviceSizes` are. Pure. */
        std::vector<BufferSizeChoice> bufferSizeChoices (const juce::Array<int>& deviceSizes, int currentSize, bool serverChoosesSize);

        /** The menu's entries for the open device (empty when none is open). */
        std::vector<BufferSizeChoice> getBufferSizeChoices (juce::AudioDeviceManager&);

        /** A latency for the menu: "6.0 ms (288 samples)", "not reported" for 0 (a driver that can't tell). Pure. */
        juce::String latencyText (int samples, double sampleRate);

        /** PIPEWIRE_QUANTUM's form of a cycle: "256/48000". Pure. */
        juce::String pipewireQuantum (int samples, double sampleRate);

        /** Linux: the buffer size the next JACK client asks PipeWire for (PIPEWIRE_QUANTUM, read when a client
            opens). `overrideEnvironment` false leaves a value the user set in the environment. Elsewhere it
            does nothing. */
        void requestJackBufferSize (int samples, double sampleRate, bool overrideEnvironment);

        /** Runs the open device at another buffer size (JACK: asks PipeWire and reopens the device; other
            drivers: through JUCE's device setup). When the open device is the chosen one, the size is kept for
            the next start. Returns an error, or "" when the device runs again. The size the device ended up with
            can differ (another program may hold PipeWire at a smaller one): ask the device. */
        juce::String setBufferSize (juce::AudioDeviceManager&, AppSettings&, int samples);

        /** The open device as a DEVICESETUP element (type, output, input, rate, buffer), or null. */
        std::unique_ptr<juce::XmlElement> describeOpenDevice (juce::AudioDeviceManager&);

        /** Whether the device described by a DEVICESETUP element is the one open now. */
        bool isOpen (juce::AudioDeviceManager&, const juce::XmlElement& setup);

        /** The device the user chose (CDAW keeps its own record of it), or null. */
        std::unique_ptr<juce::XmlElement> getPreferredDevice (AppSettings&);

        /** Opens the chosen device with its saved settings; other rates / buffer sizes only if the
            driver objects to those. A device that won't open goes into `failed`. */
        bool openPreferred (juce::AudioDeviceManager&, const juce::XmlElement& preferred, juce::StringArray& failed);

        /** Opens another working device: on Windows hardware ASIO drivers first, then Windows Audio; on
            Linux the audio interface through JACK, then the sound server's ALSA device; on macOS the
            system's own default route. Devices in `failed` (or that fail now) aren't tried. */
        bool openStandIn (juce::AudioDeviceManager&, juce::StringArray& failed);

        /** While one exists, the device settings are on screen: nothing changes the device behind
            the user's back (see AudioDeviceMonitor). */
        struct ScopedSettingsShowing
        {
            ScopedSettingsShowing();
            ~ScopedSettingsShowing();
        };

        bool areSettingsShowing();

        /** Remembers the device the user picks in the device settings. Devices opened any other way
            (a stand-in because the chosen one was busy or unplugged) never replace their choice. */
        class PreferredDeviceTracker : private juce::ChangeListener
        {
        public:
            PreferredDeviceTracker (juce::AudioDeviceManager&, std::function<void (const juce::XmlElement&)> remember);
            ~PreferredDeviceTracker() override;

        private:
            void changeListenerCallback (juce::ChangeBroadcaster*) override;

            juce::AudioDeviceManager& adm;
            std::function<void (const juce::XmlElement&)> remember;
        };

        /** Starts remembering the user's device choices in CDAW's settings (after ensureDefaultDevice). */
        std::unique_ptr<PreferredDeviceTracker> trackPreferredDevice (te::Engine&, AppSettings&);
    }
}
