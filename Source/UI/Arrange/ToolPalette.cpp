#include "ToolPalette.h"
#include "Shared/LookAndFeel/Palette.h"

namespace cdaw
{
    ToolPalette::ToolPalette (int currentTool)
        : current (currentTool)
    {
        using Icon = IconButton::Icon;

        for (auto icon : { Icon::toolSelect, Icon::toolRange, Icon::toolSplit, Icon::toolDraw, Icon::toolErase, Icon::toolMute })
        {
            auto* b = icons.add (new IconButton (icon, Palette::accent, {}));
            b->setInterceptsMouseClicks (false, false);
            addAndMakeVisible (b);
        }

        setInterceptsMouseClicks (false, false);
        setSize (numTools * cell + 2 * pad, cell + 2 * pad + captionHeight);
        trackMouse ({ -1, -1 });
    }

    juce::String ToolPalette::getToolName (int tool)
    {
        static const char* names[] = { "Select", "Range", "Split", "Draw", "Erase", "Mute" };
        return juce::isPositiveAndBelow (tool, numTools) ? names[tool] : juce::String();
    }

    void ToolPalette::placeAt (juce::Point<int> mouse, juce::Rectangle<int> within)
    {
        auto b = getLocalBounds().withPosition (mouse.x - (pad + current * cell + cell / 2), mouse.y - pad - cell / 2);
        b.setPosition (juce::jlimit (within.getX(), juce::jmax (within.getX(), within.getRight() - b.getWidth()), b.getX()),
                       juce::jlimit (within.getY(), juce::jmax (within.getY(), within.getBottom() - b.getHeight()), b.getY()));
        setBounds (b);
    }

    int ToolPalette::getToolAt (juce::Point<int> inParent) const
    {
        auto p = inParent - getPosition();

        if (! juce::Rectangle<int> (pad, pad, numTools * cell, cell).contains (p))
            return -1;

        return (p.x - pad) / cell;
    }

    void ToolPalette::trackMouse (juce::Point<int> inParent)
    {
        auto tool = getToolAt (inParent);
        hovered = tool;

        for (int i = 0; i < icons.size(); ++i)
            icons[i]->setToggleState (i == (tool >= 0 ? tool : current), juce::dontSendNotification);

        repaint();
    }

    void ToolPalette::resized()
    {
        for (int i = 0; i < icons.size(); ++i)
            icons[i]->setBounds (pad + i * cell + 2, pad + 2, cell - 4, cell - 4);
    }

    void ToolPalette::paint (juce::Graphics& g)
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (Palette::panelBackground.withAlpha (0.97f));
        g.fillRoundedRectangle (r, 8.0f);
        g.setColour (Palette::accent.withAlpha (0.8f));
        g.drawRoundedRectangle (r, 8.0f, 1.5f);

        g.setColour (hovered >= 0 ? Palette::text : Palette::textDim);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText (getToolName (hovered >= 0 ? hovered : current), getLocalBounds().removeFromBottom (captionHeight + 2),
                    juce::Justification::centred);
    }
}
