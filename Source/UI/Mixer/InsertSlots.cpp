#include "InsertSlots.h"
#include "Shared/LookAndFeel/Palette.h"
#include "../Plugins/PluginMenus.h"
#include "../Common/WheelSafeSlider.h"
#include "../../Model/MixerOps.h"
#include "../../Model/TrackOps.h"

namespace cdaw
{
    //==============================================================================
    struct InsertSlots::Row : public juce::Component
    {
        Row (te::Plugin::Ptr p, bool c, InsertSlots& o) : plugin (p), compact (c), owner (o)
        {
            power.setClickingTogglesState (false);
            power.setToggleState (plugin->isEnabled(), juce::dontSendNotification);
            power.setColour (juce::TextButton::buttonOnColourId, Palette::accentDim);
            power.setButtonText (juce::String::charToString ((juce::juce_wchar) 0x25CF));
            power.setTooltip ("Bypass on/off");
            power.onClick = [this]
            {
                plugin->edit.getUndoManager().beginNewTransaction ("Bypass plugin");
                plugin->setEnabled (! plugin->isEnabled());
            };
            addAndMakeVisible (power);

            name.setButtonText (plugin->getName() + (plugin->isMissing() ? " (missing)" : ""));
            const bool isInstrument = owner.part == Part::instrument;
            name.setTooltip (plugin->getName() + (isInstrument ? " - click to open, right-click for options"
                                                               : " - click to open, drag to reorder, right-click for options"));

            if (isInstrument)
            {
                name.setColour (juce::TextButton::buttonColourId, Palette::accentDim.withAlpha (0.5f));
                change.setButtonText (juce::String::charToString ((juce::juce_wchar) 0x25BE));
                change.setTooltip ("Choose another instrument");
                change.onClick = [this] { owner.showInstrumentMenu (change); };
                addAndMakeVisible (change);
            }

            name.onClick = [this] { if (! dragged) showWindow(); };     // a drag that ends on the name isn't a click
            name.setColour (juce::TextButton::textColourOffId, plugin->isEnabled() ? Palette::text : Palette::textDisabled);
            name.addMouseListener (this, false);
            addAndMakeVisible (name);

            if (! compact)
            {
                remove.setButtonText ("x");
                remove.setTooltip ("Remove");
                remove.onClick = [this]
                {
                    plugin->edit.getUndoManager().beginNewTransaction ("Remove plugin");
                    plugin->deleteFromParent();
                };
                addAndMakeVisible (remove);
            }
        }

        void showWindow()
        {
            if (plugin->isMissing())
            {
                plugin->edit.engine.getUIBehaviour().showWarningMessage (plugin->getName() + " is not installed or failed to load. Its settings are kept.");
                return;
            }

            plugin->showWindowExplicitly();
        }

        // Dragging the name reorders the inserts (an instrument stays first).
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu() || owner.part == Part::instrument || plugin->isSynth()
                 || (! dragged && e.getDistanceFromDragStart() < 5))
                return;

            dragged = true;
            owner.dragRow (*this, e.getEventRelativeTo (&owner).position.y);
        }

        void mouseUp (const juce::MouseEvent&) override
        {
            if (dragged)
                owner.dropRow (*this);
            dragged = false;
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            dragged = false;
            if (! e.mods.isPopupMenu())
                return;

            auto p = plugin;
            auto* owningList = p->getOwnerList();
            juce::PopupMenu m;
            m.addItem ("Open Editor", [this] { showWindow(); });
            m.addItem (p->isEnabled() ? "Bypass" : "Enable", [p]
            {
                p->edit.getUndoManager().beginNewTransaction ("Bypass plugin");
                p->setEnabled (! p->isEnabled());
            });

            if (owningList != nullptr && owner.part == Part::instrument)
            {
                m.addSubMenu ("Replace with", PluginMenus::createInstrumentMenu (*owningList));
            }
            else if (owningList != nullptr)
            {
                const auto inserts = owner.allInserts();
                const int row = owner.rows.indexOf (this), count = owner.rows.size();

                // The gap before row `r`, counted among all the list's inserts (see MixerOps::moveInsert).
                auto gapBefore = [&] (int r) { return r < count ? inserts.indexOf (owner.rows[r]->plugin.get()) : inserts.size(); };
                auto addMove = [&] (const char* text, bool possible, int slot)
                {
                    m.addItem (text, possible, false, [p, owningList, slot]
                    {
                        p->edit.getUndoManager().beginNewTransaction ("Move plugin");
                        MixerOps::moveInsert (*owningList, *p, slot);
                    });
                };

                const bool pinned = p->isSynth() || (! owner.instrumentTrack && row == 1 && owner.rows[0]->plugin->isSynth());
                addMove ("Move Up", row > 0 && ! pinned, row > 0 ? gapBefore (row - 1) : 0);
                addMove ("Move Down", row < count - 1 && ! p->isSynth(), gapBefore (juce::jmin (row + 2, count)));
            }

            if (MixerOps::canSidechain (*p))
            {
                m.addSeparator();
                m.addSubMenu ("Sidechain from", MixerOps::createSidechainMenu (*p));
            }

            if (auto ext = dynamic_cast<te::ExternalPlugin*> (p.get()))
            {
                auto latency = ext->getLatencySeconds() * 1000.0;
                m.addSeparator();
                m.addItem ("Latency: " + juce::String (latency, 1) + " ms", false, false, [] {});
                m.addItem ("Vendor: " + ext->getVendor(), false, false, [] {});
            }

            m.addSeparator();
            m.addItem ("Remove", [p]
            {
                p->edit.getUndoManager().beginNewTransaction ("Remove plugin");
                p->deleteFromParent();
            });
            m.showMenuAsync ({});
        }

        void paint (juce::Graphics& g) override
        {
            if (! compact && latencyMs > 0.05)
            {
                g.setColour (Palette::textDim);
                g.setFont (juce::FontOptions (10.0f));
                g.drawText (juce::String (latencyMs, 1) + "ms", latencyArea, juce::Justification::centredRight);
            }
        }

        // "SC" badge on the name when the plugin is keyed from another track.
        void paintOverChildren (juce::Graphics& g) override
        {
            if (sidechainName.isEmpty())
                return;

            auto badge = name.getBounds().removeFromRight (20).reduced (2, 4).toFloat();
            g.setColour (Palette::automation);
            g.fillRoundedRectangle (badge, 3.0f);
            g.setColour (Palette::windowBackground);
            g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
            g.drawText ("SC", badge, juce::Justification::centred, false);
        }

        void resized() override
        {
            auto r = getLocalBounds();
            power.setBounds (r.removeFromLeft (r.getHeight()));
            r.removeFromLeft (2);

            if (! compact)
            {
                remove.setBounds (r.removeFromRight (r.getHeight()));
                latencyArea = r.removeFromRight (40);
            }

            if (change.isVisible())
                change.setBounds (r.removeFromRight (compact ? 18 : r.getHeight()));

            name.setBounds (r);
        }

        /** Bypass state and name, after they change. */
        void syncState()
        {
            power.setToggleState (plugin->isEnabled(), juce::dontSendNotification);
            name.setButtonText (plugin->getName() + (plugin->isMissing() ? " (missing)" : ""));
            name.setColour (juce::TextButton::textColourOffId, plugin->isEnabled() ? Palette::text : Palette::textDisabled);
        }

        void refresh()
        {
            auto newLatency = plugin->getLatencySeconds() * 1000.0;
            if (std::abs (newLatency - latencyMs) > 0.01)
            {
                latencyMs = newLatency;
                repaint();
            }

            auto* source = MixerOps::getSidechainSource (*plugin);
            auto newSidechain = source != nullptr ? source->getName() : juce::String();

            if (newSidechain != sidechainName)
            {
                sidechainName = newSidechain;
                name.setTooltip (plugin->getName() + (sidechainName.isNotEmpty() ? "\nSidechain from: " + sidechainName : juce::String())
                                 + "\nClick to open, right-click for options");
                repaint();
            }
        }

        te::Plugin::Ptr plugin;
        bool compact;
        InsertSlots& owner;
        bool dragged = false;
        juce::TextButton power, name, change, remove;
        juce::Rectangle<int> latencyArea;
        double latencyMs = 0.0;
        juce::String sidechainName;
    };

    InsertSlots::InsertSlots (te::Track::Ptr t, bool c, Part partToShow) : InsertSlots (t->pluginList, c, partToShow)
    {
        track = t;
    }

    InsertSlots::InsertSlots (te::PluginList& l, bool c, Part partToShow)
        : track (l.getOwnerTrack()), list (l), compact (c), part (partToShow),
          instrumentTrack (track != nullptr && TrackOps::getKind (*track) == TrackKind::instrument)
    {
        if (part == Part::instrument)
        {
            addButton.setButtonText ("+ Instrument");
            addButton.setTooltip ("Choose this track's instrument");
            addButton.onClick = [this] { showInstrumentMenu (addButton); };
        }
        else
        {
            addButton.setButtonText ("+ Insert");
            addButton.setTooltip ("Add an insert effect");
            addButton.onClick = [this] { PluginMenus::showInsertMenu (list, -1, &addButton); };
        }

        addChildComponent (addButton);

        list.state.addListener (this);
        rebuild();
        startTimerHz (2);
    }

    InsertSlots::~InsertSlots()
    {
        list.state.removeListener (this);
    }

    juce::Array<te::Plugin*> InsertSlots::allInserts() const
    {
        juce::Array<te::Plugin*> result;

        for (auto p : list.getPlugins())
            if (MixerOps::isInsertPlugin (*p))
                result.add (p);

        return result;
    }

    void InsertSlots::showInstrumentMenu (juce::Component& target)
    {
        PluginMenus::createInstrumentMenu (list).showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target));
    }

    void InsertSlots::rebuild()
    {
        rows.clear();
        auto* instrument = instrumentTrack ? MixerOps::getInstrument (list) : nullptr;

        for (auto p : allInserts())
            if (part == Part::instrument ? p == instrument : p != instrument)
                addAndMakeVisible (rows.add (new Row (p, compact, *this)));

        // The instrument slot is a single row: the instrument, or the button to choose one.
        addButton.setVisible (part == Part::inserts || rows.isEmpty());

        dragging = nullptr;
        dropSlot = -1;
        resized();

        if (onIdealHeightChanged)
            onIdealHeightChanged();
        else if (auto* parent = getParentComponent())
            parent->resized();
    }

    void InsertSlots::handleAsyncUpdate()
    {
        if (compareAndReset (needsRebuild))
        {
            needsRowUpdate = false;
            rebuild();
        }
        else if (compareAndReset (needsRowUpdate))
        {
            for (auto r : rows)
                r->syncState();
        }
    }

    void InsertSlots::timerCallback()
    {
        if (! isShowing())
            return;

        for (auto r : rows)
            r->refresh();
    }

    int InsertSlots::getIdealHeight() const
    {
        return part == Part::instrument ? rowPitch : (rows.size() + 1) * rowPitch;
    }

    void InsertSlots::resized()
    {
        auto r = getLocalBounds();

        for (auto row : rows)
        {
            row->setBounds (r.removeFromTop (rowHeight));
            r.removeFromTop (2);
        }

        if (addButton.isVisible())
            addButton.setBounds (r.removeFromTop (rowHeight));
    }

    void InsertSlots::paint (juce::Graphics&) {}

    void InsertSlots::dragRow (Row& row, float y)
    {
        if (dragging != &row)
        {
            dragging = &row;
            row.setAlpha (0.5f);
            setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        }

        // The gap nearest the pointer, between rows (not after an instrument's place at the top).
        const int first = ! instrumentTrack && ! rows.isEmpty() && rows.getFirst()->plugin->isSynth() ? 1 : 0;
        const int slot = juce::jlimit (first, rows.size(), juce::roundToInt (y / (float) rowPitch));
        if (slot != dropSlot)
        {
            dropSlot = slot;
            repaint();
        }
    }

    void InsertSlots::dropRow (Row& row)
    {
        const int slot = dropSlot;
        const int index = rows.indexOf (&row);
        row.setAlpha (1.0f);
        dragging = nullptr;
        dropSlot = -1;
        setMouseCursor (juce::MouseCursor::NormalCursor);
        repaint();

        if (slot >= 0 && slot != index && slot != index + 1)
        {
            const auto inserts = allInserts();
            const int gap = slot < rows.size() ? inserts.indexOf (rows[slot]->plugin.get()) : inserts.size();

            row.plugin->edit.getUndoManager().beginNewTransaction ("Move plugin");
            MixerOps::moveInsert (list, *row.plugin, gap);      // the list's listener rebuilds the rows
        }
    }

    void InsertSlots::paintOverChildren (juce::Graphics& g)
    {
        if (dragging == nullptr || dropSlot < 0)
            return;

        // Where the plugin will go: a line in the gap (none when it would stay where it is).
        const int index = rows.indexOf (dragging);
        if (dropSlot == index || dropSlot == index + 1)
            return;

        const float y = (float) (dropSlot * rowPitch) - 1.0f;
        g.setColour (Palette::accent);
        g.fillRoundedRectangle (juce::Rectangle<float> (2.0f, y - 1.5f, (float) getWidth() - 4.0f, 3.0f), 1.5f);
    }

    //==============================================================================
    struct SendSlots::Row : public juce::Component
    {
        Row (te::AuxSendPlugin* s, bool c) : send (s), compact (c)
        {
            auto busName = send->edit.getAuxBusName (send->busNumber.get());
            name.setText (busName.isNotEmpty() ? busName : "Bus " + juce::String (send->busNumber.get() + 1), juce::dontSendNotification);
            name.setFont (juce::FontOptions (12.0f));
            name.setInterceptsMouseClicks (false, false);
            addAndMakeVisible (name);

            level.setSliderStyle (juce::Slider::LinearBar);
            level.setRange (-60.0, 6.0, 0.1);
            level.setSkewFactorFromMidPoint (-12.0);
            level.setValue (send->getGainDb(), juce::dontSendNotification);
            level.setTextValueSuffix (" dB");
            level.setDoubleClickReturnValue (true, 0.0);
            level.setColour (juce::Slider::trackColourId, Palette::accentDim);
            level.onDragStart = [this] { send->edit.getUndoManager().beginNewTransaction ("Send level"); };
            level.onValueChange = [this] { send->setGainDb ((float) level.getValue()); };
            addAndMakeVisible (level);

            prePost.setButtonText (MixerOps::isPostFader (*send) ? "Post" : "Pre");
            prePost.setTooltip ("Pre-fader or post-fader send");
            prePost.onClick = [this]
            {
                send->edit.getUndoManager().beginNewTransaction ("Send pre/post");
                MixerOps::setPostFader (*send, ! MixerOps::isPostFader (*send));
            };
            addAndMakeVisible (prePost);

            remove.setButtonText ("x");
            remove.onClick = [this]
            {
                send->edit.getUndoManager().beginNewTransaction ("Remove send");
                send->deleteFromParent();
            };
            addAndMakeVisible (remove);
        }

        void resized() override
        {
            auto r = getLocalBounds();
            remove.setBounds (r.removeFromRight (r.getHeight()));
            prePost.setBounds (r.removeFromRight (compact ? 30 : 38));
            r.removeFromRight (2);

            if (compact)
            {
                level.setBounds (r);
                name.setVisible (false);
                level.setTooltip (name.getText());
            }
            else
            {
                name.setBounds (r.removeFromLeft (r.getWidth() / 2));
                level.setBounds (r);
            }
        }

        te::AuxSendPlugin* send;                 // declared before keepAlive: members initialise in this order
        te::Plugin::Ptr keepAlive { send };
        bool compact;
        juce::Label name;
        WheelSafeSlider level;
        juce::TextButton prePost, remove;
    };

    SendSlots::SendSlots (te::Track::Ptr t, bool c) : track (t), compact (c)
    {
        addButton.setTooltip ("Add a send to an FX track");
        addButton.onClick = [this]
        {
            juce::PopupMenu m;
            auto& edit = track->edit;
            te::Track::Ptr tr = track;

            for (auto& bus : MixerOps::getFxBuses (edit))
            {
                if (bus.returnTrack == track.get())
                    continue;

                auto num = bus.number;
                m.addItem (bus.name, [tr, num]
                {
                    tr->edit.getUndoManager().beginNewTransaction ("Add send");
                    MixerOps::addSend (*tr, num, true);
                });
            }

            m.addSeparator();
            m.addItem ("New FX track + send", [tr]
            {
                auto& e = tr->edit;
                e.getUndoManager().beginNewTransaction ("Add FX track and send");
                if (auto fx = TrackOps::addFxTrack (e, nullptr))
                    for (auto& bus : MixerOps::getFxBuses (e))
                        if (bus.returnTrack == fx.get())
                            MixerOps::addSend (*tr, bus.number, true);
            });

            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&addButton));
        };
        addAndMakeVisible (addButton);

        track->state.addListener (this);
        rebuild();
    }

    SendSlots::~SendSlots()
    {
        track->state.removeListener (this);
    }

    void SendSlots::rebuild()
    {
        rows.clear();

        for (auto s : MixerOps::getSends (*track))
            addAndMakeVisible (rows.add (new Row (s, compact)));

        resized();

        if (onIdealHeightChanged)
            onIdealHeightChanged();
        else if (auto* parent = getParentComponent())
            parent->resized();
    }

    int SendSlots::getIdealHeight() const
    {
        return (rows.size() + 1) * InsertSlots::rowPitch;
    }

    void SendSlots::resized()
    {
        auto r = getLocalBounds();

        for (auto row : rows)
        {
            row->setBounds (r.removeFromTop (InsertSlots::rowHeight));
            r.removeFromTop (2);
        }

        addButton.setBounds (r.removeFromTop (InsertSlots::rowHeight));
    }
}
