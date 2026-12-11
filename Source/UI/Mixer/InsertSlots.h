#pragma once

#include "../../PCH.h"
#include "../Common/FlaggedAsyncUpdater.h"

namespace cdaw
{
    /** List of a track's insert plugins: power, name (opens the editor), latency, remove,
        plus an empty slot to add one. Used by the inspector and the mixer strips.

        An instrument track has two of these: `instrument` is a single slot for its instrument,
        with a button to choose another, and `inserts` lists everything else. */
    class InsertSlots : public juce::Component,
                        private juce::ValueTree::Listener,
                        private FlaggedAsyncUpdater,
                        private juce::Timer
    {
    public:
        enum class Part { inserts, instrument };

        InsertSlots (te::Track::Ptr, bool compact, Part = Part::inserts);
        InsertSlots (te::PluginList&, bool compact, Part = Part::inserts);   // e.g. the master plugin list
        ~InsertSlots() override;

        void resized() override;
        void paint (juce::Graphics&) override;
        void paintOverChildren (juce::Graphics&) override;
        int getIdealHeight() const;

        /** Called when slots are added or removed (default: the parent is re-laid out). */
        std::function<void()> onIdealHeightChanged;

        static constexpr int rowHeight = 22;
        static constexpr int rowPitch = rowHeight + 2;

    private:
        struct Row;

        /** A row being dragged to `y` (in this component), and dropped. */
        void dragRow (Row&, float y);
        void dropRow (Row&);

        /** The list's inserts in order, including an instrument shown in its own slot. */
        juce::Array<te::Plugin*> allInserts() const;
        void showInstrumentMenu (juce::Component& target);

        void rebuild();
        void handleAsyncUpdate() override;
        void timerCallback() override;
        void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree& c) override         { if (c.hasType (te::IDs::PLUGIN)) markAndUpdate (needsRebuild); }
        void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree& c, int) override  { if (c.hasType (te::IDs::PLUGIN)) markAndUpdate (needsRebuild); }
        void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override            { markAndUpdate (needsRebuild); }
        void valueTreePropertyChanged (juce::ValueTree& v, const juce::Identifier& id) override
        {
            // Bypass / rename: update the rows in place (a rebuild is only needed when plugins come or go).
            if (v.hasType (te::IDs::PLUGIN) && (id == te::IDs::enabled || id == te::IDs::name))
                markAndUpdate (needsRowUpdate);
        }

        te::Track::Ptr track;
        te::PluginList& list;
        bool compact;
        Part part;
        bool instrumentTrack;
        juce::OwnedArray<Row> rows;
        juce::TextButton addButton;
        bool needsRebuild = false, needsRowUpdate = false;
        Row* dragging = nullptr;
        int dropSlot = -1;
    };

    /** List of a track's sends: bus, level, pre/post, remove, plus "+ Send". */
    class SendSlots : public juce::Component,
                      private juce::ValueTree::Listener,
                      private FlaggedAsyncUpdater
    {
    public:
        SendSlots (te::Track::Ptr, bool compact);
        ~SendSlots() override;

        void resized() override;
        int getIdealHeight() const;

        /** Called when sends are added or removed (default: the parent is re-laid out). */
        std::function<void()> onIdealHeightChanged;

    private:
        struct Row;

        void rebuild();
        void handleAsyncUpdate() override              { if (compareAndReset (needsRebuild)) rebuild(); }
        void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree& c) override         { if (c.hasType (te::IDs::PLUGIN)) markAndUpdate (needsRebuild); }
        void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree& c, int) override  { if (c.hasType (te::IDs::PLUGIN)) markAndUpdate (needsRebuild); }
        void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override            { markAndUpdate (needsRebuild); }

        te::Track::Ptr track;
        bool compact;
        juce::OwnedArray<Row> rows;
        juce::TextButton addButton { "+ Send" };
        bool needsRebuild = false;
    };
}
