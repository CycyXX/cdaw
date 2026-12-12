#pragma once

#include "../../PCH.h"
#include "Shared/LookAndFeel/Palette.h"

namespace cdaw
{
    /** A menu of the track colours; `apply` gets the chosen one. */
    inline juce::PopupMenu createColourMenu (std::function<void (juce::Colour)> apply)
    {
        juce::PopupMenu m;

        for (int i = 0; i < Palette::trackColours.size(); ++i)
        {
            auto c = Palette::trackColours[i];
            juce::PopupMenu::Item item ("Colour " + juce::String (i + 1));
            item.setColour (c);
            item.setAction ([apply, c] { apply (c); });
            m.addItem (item);
        }

        return m;
    }
}
