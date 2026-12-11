#pragma once

#include "ArrangeHost.h"
#include "../Common/LevelMeter.h"
#include "../Common/PanKnob.h"
#include "../Common/ForwardsRightClick.h"

namespace cdaw
{
    /** Small text toggle used for M / S / R / monitor. */
    class HeaderToggle : public juce::TextButton
    {
    public:
        HeaderToggle (const juce::String& text, juce::Colour onColour, const juce::String& tip);
    };

    /** Left-hand header for one track. */
    class TrackHeader : public juce::Component,
                        private juce::Timer,
                        private juce::ChangeListener
    {
    public:
        TrackHeader (ArrangeHost&, te::Track::Ptr);
        ~TrackHeader() override;

        te::Track& getTrack()                       { return *track; }
        void startRename()                          { nameLabel.showEditor(); }

        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseMove (const juce::MouseEvent&) override;

        static te::VolumeAndPanPlugin* getVolumePlugin (te::Track&);
        static te::LevelMeterPlugin* getMeterPlugin (te::Track&);

    private:
        void timerCallback() override;
        void changeListenerCallback (juce::ChangeBroadcaster*) override
        {
            // Selection: repaint only when this track's selected state flips.
            auto selected = viewState.selectionManager.isSelected (track.get());
            if (selected != lastSelected) { lastSelected = selected; repaint(); }
        }
        bool lastSelected = false;
        void refreshButtons();
        void showInputMenu();
        bool isOnResizeEdge (int y) const           { return y >= getHeight() - 5; }

        ArrangeHost& host;
        EditViewState& viewState;
        te::Track::Ptr track;

        // Right-clicking any of these opens the track menu, like the header's background.
        juce::Label nameLabel;
        ForwardsRightClick<HeaderToggle> muteButton { "M", juce::Colour (0xfff2b134), "Mute" },
                                         soloButton { "S", juce::Colour (0xff3ccf6e), "Solo" },
                                         armButton { "R", juce::Colour (0xffe5383b), "Record enable" },
                                         monitorButton { "I", juce::Colour (0xff4fa3ff), "Input monitoring: hear this track's input while playing or recording" },
                                         takesButton { "T", juce::Colour (0xffb78cff), "Show / hide this track's take lanes" },
                                         groupButton { "G", juce::Colour (0xff4fd1c5), "Group editing: edit the tracks in this folder as one. Clips lined up across them select, move, trim, split and comp together" };
        ForwardsRightClick<juce::TextButton> inputButton, collapseButton;
        ForwardsRightClick<PanKnob> panSlider;
        ForwardsRightClick<LevelMeter> meter;

        bool resizing = false;
        int resizeStartHeight = 0;
        bool updatingSliders = false;
        bool inEditGroup = false;
        juce::String kindText;
    };
}
