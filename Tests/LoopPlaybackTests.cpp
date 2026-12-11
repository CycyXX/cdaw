// Play with the Loop button on (cmake/PatchTracktion.cmake): from the cursor, looping only a range it reaches.
#include "TestEngine.h"
#include <thread>

namespace cdaw::test
{
    struct LoopPlaybackTests : public juce::UnitTest
    {
        LoopPlaybackTests() : juce::UnitTest ("Loop playback", "CDAW") {}

        /** The play head's positions over a stretch of playback. */
        struct Trace
        {
            double first = 0, last = 0, lowest = 0, highest = 0;
            int jumpsBack = 0;
        };

        void runTest() override
        {
            auto& engine = getEngine();
            auto& dm = engine.getDeviceManager();

            te::HostedAudioDeviceInterface::Parameters params;
            params.sampleRate = 48000.0;
            params.blockSize = 256;
            params.inputChannels = 2;
            params.outputChannels = 2;

            auto& io = dm.getHostedAudioDeviceInterface();
            io.initialise (params);
            io.prepareToPlay (params.sampleRate, params.blockSize);
            dm.dispatchPendingUpdates();

            auto edit = te::test_utilities::createTestEdit (engine, 1, te::Edit::EditRole::forEditing);
            auto& transport = edit->getTransport();
            transport.ensureContextAllocated();

            std::atomic<bool> finished { false };
            std::thread audio ([&]
            {
                juce::AudioBuffer<float> block (2, params.blockSize);
                juce::MidiBuffer midi;
                const auto blockTime = std::chrono::microseconds ((juce::int64) (params.blockSize * 1.0e6 / params.sampleRate));
                auto nextBlock = std::chrono::steady_clock::now();

                while (! finished)
                {
                    block.clear();
                    midi.clear();
                    io.processBlock (block, midi);
                    nextBlock += blockTime;
                    std::this_thread::sleep_until (nextBlock);
                }
            });

            auto seconds = [] (double s) { return te::TimePosition::fromSeconds (s); };
            auto wait = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };
            auto position = [&] { return transport.getCurrentPlaybackContext()->getPosition().inSeconds(); };

            auto watch = [&] (double duration)
            {
                Trace t;
                t.first = t.last = t.lowest = t.highest = position();
                const auto end = juce::Time::getMillisecondCounterHiRes() + duration * 1000.0;

                while (juce::Time::getMillisecondCounterHiRes() < end)
                {
                    wait (10);
                    const auto p = position();

                    if (p < t.last - 0.05)
                        ++t.jumpsBack;

                    t.last = p;
                    t.lowest = juce::jmin (t.lowest, p);
                    t.highest = juce::jmax (t.highest, p);
                }

                return t;
            };

            auto playFrom = [&] (double from)
            {
                transport.stop (false, false);
                transport.setPosition (seconds (from));
                transport.play (false);
                wait (150);
                expect (transport.isPlaying());
            };

            auto setLoop = [&] (double start, double end) { transport.setLoopRange ({ seconds (start), seconds (end) }); };

            // Playing on from `from`: forwards only, and past anything it was told to loop.
            auto expectStraightOn = [&] (const Trace& t, double from, double duration)
            {
                expectEquals (t.jumpsBack, 0);
                expect (t.lowest >= from - 0.05, "From " + juce::String (t.lowest));
                expect (t.last >= from + duration, "Got to " + juce::String (t.last));
            };

            // Looping start..end after playing in from `from`.
            auto expectLooping = [&] (const Trace& t, double from, double start, double end)
            {
                expect (t.jumpsBack >= 1, "It never went round, got to " + juce::String (t.last));
                expect (t.lowest >= from - 0.05, "From " + juce::String (t.lowest));
                expect (t.highest <= end + 0.05, "Ran on to " + juce::String (t.highest));
                expect (t.last >= start - 0.05 && t.last <= end + 0.05, "Ended at " + juce::String (t.last));
            };

            transport.looping = true;

            beginTest ("Loop on without a loop range plays from the cursor");
            {
                setLoop (0.0, 0.0);
                playFrom (1.0);
                expectStraightOn (watch (1.0), 1.0, 1.0);
            }

            beginTest ("A loop ahead of the cursor is played into, then looped");
            {
                setLoop (2.0, 3.0);
                playFrom (1.0);
                expect (position() < 1.6, "Started at " + juce::String (position()));
                expectLooping (watch (2.5), 1.0, 2.0, 3.0);
            }

            beginTest ("A cursor inside the loop starts there");
            {
                setLoop (2.0, 3.0);
                playFrom (2.5);
                const auto t = watch (1.0);
                expectLooping (t, 2.0, 2.0, 3.0);
                expect (t.first >= 2.5, "Started at " + juce::String (t.first));
            }

            beginTest ("A cursor past the loop plays on");
            {
                setLoop (2.0, 3.0);
                playFrom (4.0);
                expectStraightOn (watch (1.0), 4.0, 1.0);
            }

            beginTest ("Setting a loop ahead while playing loops it when it gets there");
            {
                setLoop (0.0, 0.0);
                playFrom (0.0);
                setLoop (1.5, 2.2);
                expectLooping (watch (3.0), 0.0, 1.5, 2.2);
            }

            beginTest ("Setting a loop behind the cursor, or removing it, plays on");
            {
                setLoop (2.0, 3.0);
                playFrom (2.2);
                setLoop (0.5, 1.5);
                wait (400);
                auto from = position();
                expectStraightOn (watch (1.5), from, 1.4);

                setLoop (0.0, 0.0);
                wait (400);
                from = position();
                expectStraightOn (watch (0.8), from, 0.7);
            }

            beginTest ("Moving the cursor while playing follows the same rule");
            {
                setLoop (3.0, 4.0);
                playFrom (3.2);

                transport.setPosition (seconds (2.0));      // ahead of the loop
                wait (100);
                expect (position() < 2.5, "Jumped to " + juce::String (position()));
                expectLooping (watch (2.5), 2.0, 3.0, 4.0);

                transport.setPosition (seconds (6.0));      // past it
                wait (100);
                expectStraightOn (watch (1.0), 6.0, 1.0);

                transport.setPosition (seconds (3.5));      // back inside
                wait (100);
                expectLooping (watch (1.2), 3.0, 3.0, 4.0);
            }

            transport.stop (false, false);
            transport.looping = false;
            finished = true;
            audio.join();
        }
    };

    static LoopPlaybackTests loopPlaybackTests;
}
