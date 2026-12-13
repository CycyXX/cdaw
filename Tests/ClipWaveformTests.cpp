#include "TestEngine.h"
#include "Model/CompOps.h"
#include "Model/EditViewState.h"
#include "ClipPaintHelpers.h"

namespace cdaw::test
{
    struct ClipWaveformTests : public juce::UnitTest
    {
        ClipWaveformTests() : juce::UnitTest ("Clip waveforms", "CDAW") {}

        static void settle (int ms)
        {
            juce::MessageManager::getInstance()->runDispatchLoopUntil (ms);
        }

        void runTest() override
        {
            auto& engine = getEngine();
            auto edit = te::test_utilities::createTestEdit (engine, 1);
            auto track = te::getAudioTracks (*edit)[0];
            te::SelectionManager sm (engine);
            EditViewState vs (*edit, sm);
            vs.pixelsPerSecond = 100.0;
            StubHost host (vs);

            auto tone = [] (const char* name, float level) { return writeSineFile (name, 4.0, level, 220.0, 48000.0, 1); };
            auto t1 = tone ("wf_t1", 0.5f), t2 = tone ("wf_t2", 0.6f), t3 = tone ("wf_t3", 0.7f);

            auto make = [&] (te::Clip::Ptr clip)
            {
                auto comp = std::make_unique<ClipComponent> (host, clip);
                comp->setBounds (0, 0, (int) (clip->getPosition().getLength().inSeconds() * vs.pixelsPerSecond.get()), 90);
                return comp;
            };

            beginTest ("A new clip's waveform fills the clip once its file has loaded");
            {
                auto clip = track->insertWaveClip ("tone", t1, { { te::TimePosition(), te::TimeDuration::fromSeconds (4.0) }, {} }, false);
                auto comp = make (clip);
                auto width = comp->getWidth();

                countLitColumns (*comp);            // painted while the thumbnail may still be loading
                settle (1500);
                auto lit = countLitColumns (*comp);
                expect (lit >= width - 12, "Columns lit " + juce::String (lit) + " of " + juce::String (width));
                clip->removeFromParent();
            }

            beginTest ("Switching takes shows the new take's waveform in full");
            {
                auto clip = track->insertWaveClip ("takes", t1, { { te::TimePosition(), te::TimeDuration::fromSeconds (4.0) }, {} }, false);
                clip->addTake (t1);
                clip->addTake (t2);
                clip->addTake (t3);
                auto comp = make (clip);
                auto width = comp->getWidth();
                settle (1500);
                expect (countLitColumns (*comp) >= width - 12, "The first take shows");

                for (int row : { 1, 2, 0, 2 })
                {
                    CompOps::setActiveTake (*clip, row);
                    countLitColumns (*comp);        // painted right after the switch
                    settle (1200);
                    auto lit = countLitColumns (*comp);
                    expect (lit >= width - 12, "Take " + juce::String (row + 1) + ": columns lit " + juce::String (lit) + " of " + juce::String (width));
                }

                clip->removeFromParent();
            }

            beginTest ("Pieces of a comp show their take's waveform in full");
            {
                auto clip = track->insertWaveClip ("comp", t1, { { te::TimePosition(), te::TimeDuration::fromSeconds (4.0) }, {} }, false);
                clip->addTake (t1);
                clip->addTake (t2);
                clip->addTake (t3);
                CompOps::compRange (*track, { te::TimePosition::fromSeconds (1.0), te::TimePosition::fromSeconds (2.5) }, 2);
                expectEquals (track->getClips().size(), 3);

                std::vector<std::unique_ptr<ClipComponent>> comps;

                for (auto c : track->getClips())
                    comps.push_back (make (c));

                settle (1500);

                for (auto& comp : comps)
                {
                    auto lit = countLitColumns (*comp);
                    expect (lit >= comp->getWidth() - 12, "Piece " + comp->getClip().getName() + ": columns lit " + juce::String (lit) + " of " + juce::String (comp->getWidth()));
                }

                // Moving the cut between pieces changes offsets: the cached peaks must follow.
                CompOps::compRange (*track, { te::TimePosition::fromSeconds (0.5), te::TimePosition::fromSeconds (3.0) }, 1);
                settle (1200);

                for (auto c : track->getClips())
                {
                    auto comp = make (c);
                    settle (1200);
                    auto lit = countLitColumns (*comp);
                    expect (lit >= comp->getWidth() - 12, "After re-comping, a piece shows " + juce::String (lit) + " of " + juce::String (comp->getWidth()));
                }
            }
        }
    };

    static ClipWaveformTests clipWaveformTests;
}
