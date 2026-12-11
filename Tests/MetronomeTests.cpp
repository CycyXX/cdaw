#include "TestEngine.h"
#include "UI/Transport/MetronomePanel.h"

namespace cdaw::test
{
    struct MetronomeTests : public juce::UnitTest
    {
        MetronomeTests() : juce::UnitTest ("Metronome sounds", "CDAW") {}

        static float peakDb (const juce::File& file)
        {
            juce::WavAudioFormat wav;

            if (std::unique_ptr<juce::AudioFormatReader> reader (wav.createReaderFor (file.createInputStream().release(), true)); reader != nullptr)
            {
                juce::AudioBuffer<float> buffer ((int) reader->numChannels, (int) reader->lengthInSamples);
                reader->read (&buffer, 0, (int) reader->lengthInSamples, 0, true, true);
                return juce::Decibels::gainToDecibels (buffer.getMagnitude (0, buffer.getNumSamples()));
            }

            return -100.0f;
        }

        void runTest() override
        {
            auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("cdaw_metronome_test_" + juce::String (juce::Random::getSystemRandom().nextInt (1000000)));

            for (auto name : { "Classic", "Beep", "Woodblock" })
            {
                beginTest (juce::String (name) + ": the first beat is only a little louder than the others");
                juce::File accent, beat;
                expect (MetronomePanel::createSoundFiles (folder, name, accent, beat));
                expect (accent.existsAsFile() && beat.existsAsFile());

                auto accentDb = peakDb (accent), beatDb = peakDb (beat);
                auto over = accentDb - beatDb;
                logMessage (juce::String (name) + ": accent " + juce::String (accentDb, 1) + " dB, beat " + juce::String (beatDb, 1) + " dB");
                expect (beatDb > -30.0f && beatDb <= 0.0f, "the beat is audible and doesn't clip");
                expect (accentDb <= 0.0f, "the accent doesn't clip");
                expect (over >= 0.0f && over <= 1.5f, "the accent is " + juce::String (over, 2) + " dB over the beat");
                expect (accent != beat);

                // Asking again keeps the files.
                juce::File accent2, beat2;
                expect (MetronomePanel::createSoundFiles (folder, name, accent2, beat2));
                expect (accent2 == accent && beat2 == beat);
            }

            beginTest ("Custom is no built-in sound");
            {
                juce::File accent, beat;
                expect (! MetronomePanel::createSoundFiles (folder, "Custom", accent, beat));
            }

            folder.deleteRecursively();
        }
    };

    static MetronomeTests metronomeTests;
}
