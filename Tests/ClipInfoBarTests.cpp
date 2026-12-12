#include "TestEngine.h"
#include "Model/EditViewState.h"
#include "Model/TempoOps.h"
#include "UI/Arrange/ClipInfoBar.h"

namespace cdaw::test
{
    struct ClipInfoBarTests : public juce::UnitTest
    {
        ClipInfoBarTests() : juce::UnitTest ("Clip info bar", "CDAW") {}

        /** Types into a field the way the user does: sets the text and sends the change. */
        static void type (juce::Label& l, const juce::String& text)
        {
            l.setText (text, juce::dontSendNotification);
            l.onTextChange();
        }

        void runTest() override
        {
            auto& engine = getEngine();
            auto edit = te::test_utilities::createTestEdit (engine, 2);
            auto tracks = te::getAudioTracks (*edit);
            TempoOps::setTempoAt (*edit, te::TimePosition(), 120.0);   // a bar is 2 s
            te::SelectionManager sm (engine);
            EditViewState vs (*edit, sm);
            ClipInfoBar bar (*edit, vs);
            bar.setBounds (0, 0, 900, ClipInfoBar::barHeight);

            auto file = writeSineFile ("infobar_tone", 4.0, 0.5f, 220.0, 48000.0, 1);
            auto four = te::TimeRange (te::TimePosition(), te::TimeDuration::fromSeconds (4.0));
            auto a = tracks[0]->insertWaveClip ("Alpha", file, { four, {} }, false);
            auto b = tracks[1]->insertWaveClip ("Beta", file, { four, {} }, false);
            auto midi = tracks[0]->insertMIDIClip ("Tune", { te::TimePosition::fromSeconds (6.0), te::TimeDuration::fromSeconds (2.0) }, nullptr);

            beginTest ("Nothing selected: the fields are hidden");
            {
                sm.deselectAll();
                bar.refreshNow();
                expect (! bar.nameField.isVisible());
                expect (! bar.startField.isVisible());
            }

            beginTest ("One clip: the fields show its values");
            {
                sm.selectOnly (a.get());
                bar.refreshNow();
                expect (bar.nameField.isVisible());
                expectEquals (bar.nameField.getText(), juce::String ("Alpha"));
                expectEquals (bar.gainField.getText(), juce::String ("0.0 dB"));
                expectEquals (bar.startField.getText(), juce::String ("1.1.000"));
                expectEquals (bar.endField.getText(), juce::String ("3.1.000"));
                expectEquals (bar.lengthField.getText(), juce::String ("2.0.000"));
                expect (! bar.muteButton.getToggleState());
                expect (! bar.loopButton.isEnabled(), "Audio clips don't loop");
            }

            beginTest ("Typing sets the clip, and one undo takes it back");
            {
                auto& um = edit->getUndoManager();

                type (bar.nameField, "Renamed");
                expectEquals (a->getName(), juce::String ("Renamed"));
                um.undo();
                expectEquals (a->getName(), juce::String ("Alpha"));

                type (bar.gainField, "-6");
                expectWithinAbsoluteError (a->getGainDB(), -6.0f, 0.01f);
                expectEquals (bar.gainField.getText(), juce::String ("-6.0 dB"));

                type (bar.fadeInField, "250ms");
                expectWithinAbsoluteError (a->getFadeIn().inSeconds(), 0.25, 0.001);
                type (bar.fadeOutField, "0.5");
                expectWithinAbsoluteError (a->getFadeOut().inSeconds(), 0.5, 0.001);

                bar.muteButton.setToggleState (true, juce::sendNotificationSync);
                expect (a->isMuted());
                bar.muteButton.setToggleState (false, juce::sendNotificationSync);
                expect (! a->isMuted());
            }

            beginTest ("Start moves the clip, End and Length trim it");
            {
                type (bar.startField, "2.1.000");
                expectWithinAbsoluteError (a->getPosition().getStart().inSeconds(), 2.0, 0.001);
                expectWithinAbsoluteError (a->getPosition().getLength().inSeconds(), 4.0, 0.001);

                type (bar.lengthField, "1.0.000");
                expectWithinAbsoluteError (a->getPosition().getLength().inSeconds(), 2.0, 0.001);
                expectEquals (bar.endField.getText(), juce::String ("3.1.000"));

                type (bar.endField, "2.3.000");
                expectWithinAbsoluteError (a->getPosition().getEnd().inSeconds(), 3.0, 0.001);
                expectEquals (bar.lengthField.getText(), juce::String ("0.2.000"));

                type (bar.startField, "nonsense");
                expectWithinAbsoluteError (a->getPosition().getStart().inSeconds(), 2.0, 0.001);
                expectEquals (bar.startField.getText(), juce::String ("2.1.000"));
            }

            beginTest ("Several clips: differing values show *, and typing sets all of them");
            {
                sm.deselectAll();
                sm.addToSelection (a.get());
                sm.addToSelection (b.get());
                bar.refreshNow();
                expectEquals (bar.nameField.getText(), juce::String ("*"));
                expectEquals (bar.startField.getText(), juce::String ("*"));
                expectEquals (bar.gainField.getText(), juce::String ("*"));

                type (bar.nameField, "Both");
                expectEquals (a->getName(), juce::String ("Both"));
                expectEquals (b->getName(), juce::String ("Both"));

                type (bar.gainField, "3");
                expectWithinAbsoluteError (a->getGainDB(), 3.0f, 0.01f);
                expectWithinAbsoluteError (b->getGainDB(), 3.0f, 0.01f);
                expectEquals (bar.gainField.getText(), juce::String ("3.0 dB"));

                bar.muteButton.setToggleState (true, juce::sendNotificationSync);
                expect (a->isMuted() && b->isMuted());
                bar.muteButton.setToggleState (false, juce::sendNotificationSync);
            }

            beginTest ("A MIDI clip can be looped from the bar");
            {
                sm.selectOnly (midi.get());
                bar.refreshNow();
                expect (bar.loopButton.isEnabled());
                expect (! bar.gainField.isEnabled());
                bar.loopButton.setToggleState (true, juce::sendNotificationSync);
                expect (midi->isLooping());
                bar.loopButton.setToggleState (false, juce::sendNotificationSync);
                expect (! midi->isLooping());
            }

            beginTest ("Length text reads back what it writes, over a tempo change");
            {
                TempoOps::setTempoAt (*edit, te::TimePosition::fromSeconds (2.0), 90.0);
                auto start = te::TimePosition::fromSeconds (1.0);
                for (double secs : { 0.5, 2.0, 3.37, 8.0 })
                {
                    auto text = TempoOps::formatLength (*edit, start, te::TimeDuration::fromSeconds (secs));
                    auto back = TempoOps::parseLength (*edit, start, text);
                    expect (back.has_value());
                    if (back)
                        expectWithinAbsoluteError (back->inSeconds(), secs, 0.002, text);
                }
                expect (! TempoOps::parseLength (*edit, start, "x.y").has_value());
            }

            sm.deselectAll();
        }
    };

    static ClipInfoBarTests clipInfoBarTests;
}
