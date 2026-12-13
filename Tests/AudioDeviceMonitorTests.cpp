#include "TestEngine.h"
#include "Engine/AudioDeviceMonitor.h"

namespace cdaw::test
{
    struct AudioDeviceMonitorTests : public juce::UnitTest
    {
        AudioDeviceMonitorTests() : juce::UnitTest ("Audio device monitor", "CDAW") {}

        /** A device whose state the test sets; counts what the monitor asks of it. */
        struct FakeDevice : public AudioDeviceMonitor::Device
        {
            bool running = true, onPreferred = true, preferredAvailable = true, runsWhenReopened = true, busy = false;
            int reopens = 0, switches = 0, transportStops = 0;

            bool isRunning() override               { return running; }
            bool isOnPreferred() override           { return onPreferred; }
            bool isBusy() override                  { return busy; }
            void stopTransport() override           { ++transportStops; }
            juce::String describeOpen() override    { return onPreferred ? "Interface" : "Stand-in"; }
            juce::String preferredName() override   { return "Interface"; }

            Opened reopen() override
            {
                ++reopens;
                running = runsWhenReopened;
                onPreferred = preferredAvailable;
                return preferredAvailable ? Opened::preferred : Opened::standIn;
            }

            bool switchToPreferred() override
            {
                ++switches;
                onPreferred = preferredAvailable;
                return preferredAvailable;
            }
        };

        struct Rig
        {
            Rig()
            {
                auto d = std::make_unique<FakeDevice>();
                fake = d.get();
                monitor = std::make_unique<AudioDeviceMonitor> (std::move (d), [this] (const juce::String& m) { messages.add (m); });
            }

            /** One check per second from `from` to `to` (inclusive). */
            void run (int from, int to, bool inFront = true)
            {
                for (int t = from; t <= to; ++t)
                    monitor->check (t, inFront);
            }

            FakeDevice* fake = nullptr;
            std::unique_ptr<AudioDeviceMonitor> monitor;
            juce::StringArray messages;
        };

        void runTest() override
        {
            beginTest ("Running audio is left alone");
            {
                Rig r;
                r.run (0, 300);
                expectEquals (r.fake->reopens + r.fake->switches, 0);
                expect (r.messages.isEmpty());
            }

            beginTest ("Audio that stops is reconnected after 3 s, stopping the transport");
            {
                Rig r;
                r.run (0, 10);
                r.fake->running = false;
                r.run (11, 12);
                expectEquals (r.fake->reopens, 0, "a moment's silence isn't a failure");
                r.run (13, 13);
                expectEquals (r.fake->reopens, 1);
                expectEquals (r.fake->transportStops, 1);
                expect (r.messages[0].contains ("reconnected"));
                r.run (14, 100);
                expectEquals (r.fake->reopens, 1, "running again: nothing more to do");
            }

            beginTest ("If the chosen device is gone, a stand-in takes over");
            {
                Rig r;
                r.fake->preferredAvailable = false;
                r.fake->running = false;
                r.run (0, 3);
                expectEquals (r.fake->reopens, 1);
                expect (! r.fake->onPreferred);
                expect (r.messages[0].contains ("Stand-in"));
            }

            beginTest ("Reopening gives up after three tries that don't get audio running, until something changes");
            {
                Rig r;
                r.fake->running = false;
                r.fake->runsWhenReopened = false;
                r.run (0, 200);
                expectEquals (r.fake->reopens, 3);
                expect (r.messages[r.messages.size() - 1].contains ("keeps stopping"));

                const auto said = r.messages.size();
                r.run (201, 400);
                expectEquals (r.fake->reopens, 3);
                expectEquals (r.messages.size(), said, "said once, not every second");

                r.monitor->devicesChanged (401);
                r.run (402, 402);
                expectEquals (r.fake->reopens, 4, "a device change is worth another try");
            }

            beginTest ("On a stand-in it switches back when devices change or CDAW comes to the front, spaced out, never while playing");
            {
                Rig r;
                r.fake->onPreferred = false;
                r.fake->preferredAvailable = false;

                r.run (0, 5);
                r.monitor->devicesChanged (6);
                r.run (7, 19);
                expectEquals (r.fake->switches, 0, "not in the first 20 s");
                r.run (20, 20);
                expectEquals (r.fake->switches, 1, "the device change is acted on once allowed");

                r.run (21, 100);
                expectEquals (r.fake->switches, 1, "no reason to try again");

                r.run (101, 101, false);
                r.run (102, 102, true);
                expectEquals (r.fake->switches, 1, "came to the front, but the busy driver gets 2 min of peace");

                r.run (139, 139, false);
                r.run (140, 140, true);
                expectEquals (r.fake->switches, 2);

                r.fake->preferredAvailable = true;
                r.fake->busy = true;
                r.run (299, 299, false);
                r.run (300, 300, true);
                expectEquals (r.fake->switches, 2, "not while playing or recording");

                r.fake->busy = false;
                r.run (301, 301, false);
                r.run (302, 302, true);
                expectEquals (r.fake->switches, 3);
                expect (r.fake->onPreferred);
                expect (r.messages[r.messages.size() - 1].contains ("Switched back"));

                r.run (303, 400, true);
                expectEquals (r.fake->switches, 3, "on the chosen device: nothing to switch");
            }

            beginTest ("Its own switching doesn't count as a device change");
            {
                Rig r;
                r.fake->onPreferred = false;
                r.fake->preferredAvailable = false;
                r.run (0, 20);
                r.monitor->devicesChanged (21);
                r.run (22, 22);
                expectEquals (r.fake->switches, 1);

                r.monitor->devicesChanged (23);        // the echo of that switch
                r.run (24, 200);
                expectEquals (r.fake->switches, 1);
            }

            beginTest ("A sound server's ALSA device opens with 8 channels, not every channel it offers");
            {
                auto setupFor = [] (const juce::String& type, const juce::String& name)
                {
                    auto xml = std::make_unique<juce::XmlElement> ("DEVICESETUP");
                    xml->setAttribute ("deviceType", type);
                    xml->setAttribute ("audioOutputDeviceName", name);
                    xml->setAttribute ("audioInputDeviceName", name);
                    return xml;
                };

                auto pipewire = setupFor ("ALSA", "Default ALSA Output (currently PipeWire Media Server)");
                AudioDeviceSetup::limitSoundServerChannels (*pipewire);

               #if JUCE_LINUX
                expectEquals (pipewire->getStringAttribute ("audioDeviceInChans"), juce::String ("11111111"));
                expectEquals (pipewire->getStringAttribute ("audioDeviceOutChans"), juce::String ("11111111"));
               #else
                expect (! pipewire->hasAttribute ("audioDeviceInChans"));
               #endif

                // A choice made in the audio settings stays, whatever its size.
                auto chosen = setupFor ("ALSA", "pipewire");
                chosen->setAttribute ("audioDeviceInChans", "1");
                chosen->setAttribute ("audioDeviceOutChans", "111111111111");
                AudioDeviceSetup::limitSoundServerChannels (*chosen);
                expectEquals (chosen->getStringAttribute ("audioDeviceInChans"), juce::String ("1"));
                expectEquals (chosen->getStringAttribute ("audioDeviceOutChans"), juce::String ("111111111111"));

                // Hardware devices and other device types keep the default.
                auto hardware = setupFor ("ALSA", "USB Audio, USB Audio; Direct hardware device without any conversions");
                AudioDeviceSetup::limitSoundServerChannels (*hardware);
                expect (! hardware->hasAttribute ("audioDeviceInChans"));

                auto asio = setupFor ("ASIO", "Yamaha Steinberg USB ASIO");
                AudioDeviceSetup::limitSoundServerChannels (*asio);
                expect (! asio->hasAttribute ("audioDeviceInChans"));
            }

            beginTest ("JACK: the audio interface is the default device");
            {
                const juce::String ur44 = "Steinberg UR44C [ALSA UCM error] 0";
                const juce::String ryzen = "Ryzen HD Audio Controller Speaker";

                // This machine's physical ports: the interface (6 out, 8 in) and the laptop's speaker and mics.
                juce::StringArray playback, capture;

                for (auto* p : { "playback_AUX0", "playback_AUX1", "playback_AUX2", "playback_AUX3", "playback_AUX4", "playback_AUX5" })
                    playback.add (ur44 + ":" + p);

                playback.add (ryzen + ":playback_FL");
                playback.add (ryzen + ":playback_FR");

                capture.add ("Ryzen HD Audio Controller Headset Mono Microphone:capture_FL");

                for (int i = 0; i < 8; ++i)
                    capture.add (ur44 + ":capture_AUX" + juce::String (i));

                auto picked = AudioDeviceSetup::pickJackInterface (playback, capture);
                expect (picked.has_value());

                if (picked.has_value())
                {
                    expectEquals (picked->output, ur44);
                    expectEquals (picked->input, ur44);     // it has capture ports, though the mic is listed first
                }

                // The client with the most playback ports wins, whatever the order; a tie goes to the first.
                auto reversed = playback;
                std::reverse (reversed.begin(), reversed.end());
                expectEquals (AudioDeviceSetup::pickJackInterface (reversed, capture)->output, ur44);
                expectEquals (AudioDeviceSetup::pickJackInterface ({ "B:out_1", "A:out_1" }, {})->output, juce::String ("B"));

                // Nothing to record on the playback client: record from the client with the most capture ports.
                auto split = AudioDeviceSetup::pickJackInterface ({ "Speaker:playback_FL", "Speaker:playback_FR" },
                                                                  { "Mic:capture_FL", "Webcam:capture_FL", "Webcam:capture_FR" });
                expect (split.has_value());

                if (split.has_value())
                {
                    expectEquals (split->output, juce::String ("Speaker"));
                    expectEquals (split->input, juce::String ("Webcam"));
                }

                // Playback only: no input. No playback ports: no device.
                auto playOnly = AudioDeviceSetup::pickJackInterface ({ "Speaker:playback_FL" }, {});
                expect (playOnly.has_value() && playOnly->input.isEmpty());
                expect (! AudioDeviceSetup::pickJackInterface ({}, { "Mic:capture_FL" }).has_value());
                expect (! AudioDeviceSetup::pickJackInterface ({}, {}).has_value());
            }

            beginTest ("Audio > Buffer Size offers the sizes the device can run");
            {
                using AudioDeviceSetup::bufferSizeChoices;

                auto samplesOf = [] (const std::vector<AudioDeviceSetup::BufferSizeChoice>& choices, bool wantAvailable)
                {
                    juce::Array<int> sizes;

                    for (auto& c : choices)
                        if (c.available == wantAvailable)
                            sizes.add (c.samples);

                    return sizes;
                };

                // An audio server (PipeWire through JACK) takes any size; the one it runs at is ticked.
                auto server = bufferSizeChoices ({ 128 }, 128, true);
                expectEquals ((int) server.size(), 7);
                expectEquals (samplesOf (server, true).size(), 7);
                expectEquals (samplesOf (server, false).size(), 0);

                int ticked = 0, tickedSamples = 0;

                for (auto& c : server)
                    if (c.current)
                    {
                        ++ticked;
                        tickedSamples = c.samples;
                    }

                expectEquals (ticked, 1);
                expectEquals (tickedSamples, 128);

                // A driver offers its own sizes: the others are greyed out.
                auto driver = bufferSizeChoices ({ 64, 128, 256 }, 256, false);
                expect (samplesOf (driver, true) == juce::Array<int> (64, 128, 256));

                // A size outside the list (480) is shown, in order, ticked, and can be picked again.
                auto odd = bufferSizeChoices ({ 480 }, 480, false);
                expectEquals ((int) odd.size(), 8);
                expectEquals (odd[4].samples, 480);
                expect (odd[4].current && odd[4].available);

                // No device, no ticks.
                for (auto& c : bufferSizeChoices ({}, 0, false))
                    expect (! c.current && ! c.available);

                expectEquals (AudioDeviceSetup::latencyText (288, 48000.0), juce::String ("6.0 ms (288 samples)"));
                expectEquals (AudioDeviceSetup::latencyText (0, 48000.0), juce::String ("not reported"));
                expectEquals (AudioDeviceSetup::latencyText (128, 0.0), juce::String ("128 samples"));

                expectEquals (AudioDeviceSetup::pipewireQuantum (256, 48000.0), juce::String ("256/48000"));
                expectEquals (AudioDeviceSetup::pipewireQuantum (64, 0.0), juce::String ("64/48000"));     // unknown rate: 48 kHz
                expectEquals (AudioDeviceSetup::pipewireQuantum (128, 44100.4), juce::String ("128/44100"));
            }

            // Last: the settings count as showing for 2 s (real time) after they close.
            beginTest ("Nothing changes while the device settings are open");
            {
                Rig r;
                AudioDeviceSetup::ScopedSettingsShowing showing;
                r.fake->running = false;
                r.run (0, 60);
                expectEquals (r.fake->reopens, 0);
            }
        }
    };

    static AudioDeviceMonitorTests audioDeviceMonitorTests;
}
