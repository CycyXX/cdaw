#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace cdaw
{
    /** A slider that ignores sideways scrolling. JUCE's Slider also moves on a horizontal wheel
        (or Shift + wheel), so scrolling a mixer or inspector sideways with the pointer over a
        fader or knob changed the fader instead. Those events go to the parent (the scroll area)
        here; the plain vertical wheel still moves the slider. */
    class WheelSafeSlider : public juce::Slider
    {
    public:
        using juce::Slider::Slider;

        static bool isSideways (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
        {
            return e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY);
        }

        void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
        {
            if (isSideways (e, w))
                juce::Component::mouseWheelMove (e, w);     // on to the parent
            else
                juce::Slider::mouseWheelMove (e, w);
        }
    };
}
