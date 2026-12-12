#pragma once

#include "../../PCH.h"
#include "../../Model/EditViewState.h"
#include "../Common/FlaggedAsyncUpdater.h"

namespace cdaw
{
    /** A row under the transport bar for the selected clips: mute, name, colour, gain, fades, loop,
        start, end and length. With several clips selected, a field whose value differs shows "*";
        typing into a field sets it on every selected clip (one undo step). Nothing selected: the
        fields are hidden and a hint shows. */
    class ClipInfoBar : public juce::Component,
                        private juce::ChangeListener,
                        private juce::ValueTree::Listener,
                        private FlaggedAsyncUpdater
    {
    public:
        ClipInfoBar (te::Edit&, EditViewState&);
        ~ClipInfoBar() override;

        static constexpr int barHeight = 46;

        void paint (juce::Graphics&) override;
        void resized() override;

        /** Reads the selection into the fields now (otherwise this happens a moment after a change). */
        void refreshNow();

        // The fields are public so tests can type into them.
        juce::ToggleButton muteButton { "Mute" }, loopButton { "Loop" };
        juce::Label nameField, gainField, fadeInField, fadeOutField, startField, endField, lengthField;
        juce::TextButton colourButton;

    private:
        void changeListenerCallback (juce::ChangeBroadcaster*) override     { triggerAsyncUpdate(); }
        void handleAsyncUpdate() override                                   { refreshNow(); }
        void valueTreePropertyChanged (juce::ValueTree& v, const juce::Identifier&) override;
        void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override        { triggerAsyncUpdate(); }
        void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override { triggerAsyncUpdate(); }

        juce::ReferenceCountedArray<te::Clip> getClips() const;
        void setUpField (juce::Label&, const juce::String& tooltip, std::function<void()> onChange);
        void applyToClips (const juce::String& transaction, std::function<void (te::Clip&)>);
        void showColourMenu();

        te::Edit& edit;
        EditViewState& viewState;
        int shownCount = 0;
        te::Clip::Ptr shownColourClip;
    };
}
