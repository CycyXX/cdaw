#include "TestEngine.h"
#include "Model/EditViewState.h"
#include "Model/ProjectSession.h"
#include "UI/Arrange/ArrangeView.h"
#include "UI/Arrange/ToolPalette.h"
#include "Shared/LookAndFeel/CDAWLookAndFeel.h"

namespace cdaw::test
{
    struct ToolPaletteTests : public juce::UnitTest
    {
        ToolPaletteTests() : juce::UnitTest ("Tool palette", "CDAW") {}

        static void pump (int ms)   { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

        /** A right-button mouse event at `pos` in `c`. */
        static juce::MouseEvent rightEvent (juce::Component& c, juce::Point<int> pos)
        {
            auto source = juce::Desktop::getInstance().getMainMouseSource();
            auto now = juce::Time::getCurrentTime();
            return { source, pos.toFloat(), juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                     &c, &c, now, pos.toFloat(), now, 1, false };
        }

        static ToolPalette* findPalette (juce::Component& parent)
        {
            for (auto* child : parent.getChildren())
                if (auto* p = dynamic_cast<ToolPalette*> (child))
                    return p;

            return nullptr;
        }

        void runTest() override
        {
            beginTest ("The palette puts the current tool under the mouse and finds tools by position");
            {
                for (int current : { 0, 3, 5 })
                {
                    ToolPalette palette (current);
                    palette.placeAt ({ 400, 300 }, { 0, 0, 1000, 800 });
                    expectEquals (palette.getToolAt ({ 400, 300 }), current);
                    expectEquals (palette.getToolAt ({ 400 + ToolPalette::cell, 300 }), current + 1 < ToolPalette::numTools ? current + 1 : -1);
                    expectEquals (palette.getToolAt ({ 400, 300 + 200 }), -1);
                }

                ToolPalette corner (3);
                corner.placeAt ({ 5, 5 }, { 0, 0, 1000, 800 });
                expect (juce::Rectangle<int> (0, 0, 1000, 800).contains (corner.getBounds()), "Stays inside the view");
                corner.placeAt ({ 995, 795 }, { 0, 0, 1000, 800 });
                expect (juce::Rectangle<int> (0, 0, 1000, 800).contains (corner.getBounds()), "Stays inside the view");

                expectEquals (ToolPalette::getToolName (2), juce::String ("Split"));
            }

            beginTest ("A quick right-click runs the menu; holding shows the tools, and releasing over one picks it");
            {
                CDAWLookAndFeel laf;
                juce::LookAndFeel::setDefaultLookAndFeel (&laf);

                auto dir = getTestDir().getChildFile ("ToolPalette");
                dir.deleteRecursively();
                dir.createDirectory();

                {
                    ProjectSession session (getEngine(), ProjectSession::createProjectFolder (dir, "Palette"));
                    auto& vs = session.getViewState();
                    ArrangeView arrange (session, vs);
                    arrange.setBounds (0, 0, 1000, 600);
                    pump (100);

                    int menus = 0;
                    const juce::Point<int> at (500, 300);
                    vs.tool = 0;

                    // A quick click.
                    arrange.beginRightPress (rightEvent (arrange, at), [&] { ++menus; });
                    expect (findPalette (arrange) == nullptr);
                    arrange.endRightPress (rightEvent (arrange, at));
                    expectEquals (menus, 1, "The menu opens on release");
                    expect (findPalette (arrange) == nullptr);

                    // A hold, released over the Mute tool.
                    arrange.beginRightPress (rightEvent (arrange, at), [&] { ++menus; });
                    pump (500);
                    auto* palette = findPalette (arrange);
                    expect (palette != nullptr, "The palette appears after a hold");

                    if (palette != nullptr)
                    {
                        auto overMute = palette->getBounds().getPosition() + juce::Point<int> (ToolPalette::pad + 5 * ToolPalette::cell + 10, ToolPalette::pad + 10);
                        arrange.dragRightPress (rightEvent (arrange, overMute));
                        expectEquals (palette->getHoveredTool(), 5);
                        arrange.endRightPress (rightEvent (arrange, overMute));
                    }

                    expectEquals (vs.tool.get(), 5, "The tool under the mouse is chosen");
                    expectEquals (menus, 1, "A hold doesn't open the menu");
                    expect (findPalette (arrange) == nullptr, "The palette is gone after the release");

                    // A hold, released away from the tools: nothing changes.
                    arrange.beginRightPress (rightEvent (arrange, at), [&] { ++menus; });
                    pump (500);
                    arrange.dragRightPress (rightEvent (arrange, { 10, 10 }));
                    arrange.endRightPress (rightEvent (arrange, { 10, 10 }));
                    expectEquals (vs.tool.get(), 5);
                    expectEquals (menus, 1);
                    expect (findPalette (arrange) == nullptr);

                    // A release after the palette has gone doesn't repeat anything.
                    arrange.endRightPress (rightEvent (arrange, at));
                    expectEquals (menus, 1);
                }

                juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
            }
        }
    };

    static ToolPaletteTests toolPaletteTests;
}
