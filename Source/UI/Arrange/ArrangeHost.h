#pragma once

#include "../../PCH.h"
#include "../../Model/EditViewState.h"

namespace cdaw
{
    /** What clip and lane components need from the arrangement view that owns them.
        Mouse events passed here are already relative to the host. */
    struct ArrangeHost
    {
        virtual ~ArrangeHost() = default;

        virtual EditViewState& getViewState() = 0;
        virtual juce::Component& asComponent() = 0;

        // Clip moving (ghost drag, applied on mouse-up)
        virtual void beginClipDrag (te::Clip& grabbed, const juce::MouseEvent&) = 0;
        virtual void continueClipDrag (const juce::MouseEvent&) = 0;
        virtual void endClipDrag (const juce::MouseEvent&) = 0;

        // Range selection / lane clicks
        virtual void laneMouseDown (te::Track&, const juce::MouseEvent&) = 0;
        virtual void laneMouseDrag (te::Track&, const juce::MouseEvent&) = 0;
        virtual void laneMouseUp (te::Track&, const juce::MouseEvent&) = 0;

        /** The right button went down on a lane or clip. Released within a moment, `onQuickClick`
            (the context menu) runs on release; held, the tool palette shows instead and the tool under
            the mouse is chosen on release. The events are the ones of that press (relative to the host). */
        virtual void beginRightPress (const juce::MouseEvent&, std::function<void()> onQuickClick) = 0;
        virtual void dragRightPress (const juce::MouseEvent&) = 0;
        virtual void endRightPress (const juce::MouseEvent&) = 0;

        virtual void showClipMenu (te::Clip&) = 0;
        virtual void openClipEditor (te::Clip&) = 0;
        virtual void showTrackMenu (te::Track&) = 0;
        virtual void trackHeightChanged() = 0;
    };
}
