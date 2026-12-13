#pragma once

#include "TestEngine.h"
#include "Model/EditViewState.h"
#include "UI/Arrange/ClipComponent.h"

namespace cdaw::test
{
    /** Just enough of the arrangement for a clip to paint itself. */
    struct StubHost : public ArrangeHost
    {
        explicit StubHost (EditViewState& vs) : viewState (vs) {}

        EditViewState& getViewState() override                              { return viewState; }
        juce::Component& asComponent() override                             { return dummy; }
        void beginClipDrag (te::Clip&, const juce::MouseEvent&) override    {}
        void continueClipDrag (const juce::MouseEvent&) override            {}
        void endClipDrag (const juce::MouseEvent&) override                 {}
        void laneMouseDown (te::Track&, const juce::MouseEvent&) override  {}
        void laneMouseDrag (te::Track&, const juce::MouseEvent&) override  {}
        void laneMouseUp (te::Track&, const juce::MouseEvent&) override    {}
        void beginRightPress (const juce::MouseEvent&, std::function<void()>) override {}
        void dragRightPress (const juce::MouseEvent&) override              {}
        void endRightPress (const juce::MouseEvent&) override               {}
        void showClipMenu (te::Clip&) override                              {}
        void openClipEditor (te::Clip&) override                            {}
        void showTrackMenu (te::Track&) override                            {}
        void trackHeightChanged() override                                  {}

        EditViewState& viewState;
        juce::Component dummy;
    };

    /** Columns of a clip's body that show something light: the waveform of a loud, steady tone fills
        every column of the clip it is under. */
    inline int countLitColumns (juce::Component& c)
    {
        juce::Image image (juce::Image::ARGB, c.getWidth(), c.getHeight(), true);
        juce::Graphics g (image);
        c.paintEntireComponent (g, false);

        int lit = 0;

        for (int x = 4; x < c.getWidth() - 4; ++x)
        {
            bool any = false;

            for (int y = c.getHeight() / 2 - 8; y < c.getHeight() / 2 + 8 && ! any; ++y)
                any = image.getPixelAt (x, y).getPerceivedBrightness() > 0.6f;

            lit += any ? 1 : 0;
        }

        return lit;
    }
}
