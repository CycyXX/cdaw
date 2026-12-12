#pragma once

#include "../../PCH.h"
#include "../Transport/TransportBar.h"

namespace cdaw
{
    /** The tool choice that pops up where the mouse is held down with the right button: a row of the
        tool icons with the current one under the cursor. It takes no mouse events itself; the view
        that shows it passes the mouse position and, on release, asks which tool is under it. */
    class ToolPalette : public juce::Component
    {
    public:
        explicit ToolPalette (int currentTool);

        static constexpr int numTools = 6;
        static constexpr int cell = 42;
        static constexpr int pad = 6;
        static constexpr int captionHeight = 18;

        static juce::String getToolName (int tool);

        /** Positions the palette so the current tool's icon is under `mouse`, kept inside `within`. */
        void placeAt (juce::Point<int> mouse, juce::Rectangle<int> within);

        /** The tool under a position in the parent's coordinates, or -1. */
        int getToolAt (juce::Point<int> inParent) const;

        /** Highlights the tool under a position in the parent's coordinates (none: no highlight). */
        void trackMouse (juce::Point<int> inParent);
        int getHoveredTool() const                  { return hovered; }

        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        int current, hovered = -1;
        juce::OwnedArray<IconButton> icons;
    };
}
