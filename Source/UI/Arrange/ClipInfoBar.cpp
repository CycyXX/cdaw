#include "ClipInfoBar.h"
#include "Shared/LookAndFeel/Palette.h"
#include "../Common/ColourMenu.h"
#include "../../Model/ClipOps.h"
#include "../../Model/CompOps.h"
#include "../../Model/TempoOps.h"

namespace cdaw
{
    namespace
    {
        constexpr int fieldHeight = 24;
        constexpr int captionHeight = 12;

        /** The common value of `get` over the clips, if they agree. */
        template <typename Clips, typename Get>
        auto commonValue (const Clips& clips, Get get) -> std::optional<decltype (get (*clips.getFirst()))>
        {
            if (clips.isEmpty())
                return std::nullopt;

            auto first = get (*clips.getFirst());
            for (auto c : clips)
                if (get (*c) != first)
                    return std::nullopt;

            return first;
        }

        double parseSeconds (juce::String text)
        {
            text = text.trim();
            if (text.endsWithIgnoreCase ("ms"))
                return text.dropLastCharacters (2).getDoubleValue() / 1000.0;
            return text.upToFirstOccurrenceOf (" ", false, false).getDoubleValue();
        }

        juce::String formatSeconds (double seconds)
        {
            return juce::String (seconds, 3) + " s";
        }
    }

    ClipInfoBar::ClipInfoBar (te::Edit& e, EditViewState& vs)
        : edit (e), viewState (vs)
    {
        for (auto* b : { &muteButton, &loopButton })
        {
            b->setColour (juce::ToggleButton::textColourId, Palette::text);
            b->setColour (juce::ToggleButton::tickColourId, Palette::accent);
            addChildComponent (*b);
        }

        muteButton.setTooltip ("Mute the selected clips");
        muteButton.onClick = [this]
        {
            const bool mute = muteButton.getToggleState();
            applyToClips ("Mute clips", [mute] (te::Clip& c) { ClipOps::setMuted ({ &c }, mute); });
        };

        loopButton.setTooltip ("Loop the selected MIDI clips: their content repeats when the end is dragged out");
        loopButton.onClick = [this]
        {
            const bool loop = loopButton.getToggleState();
            applyToClips ("Loop clips", [loop] (te::Clip& c) { if (ClipOps::canToggleLoop (c)) ClipOps::setLooping (c, loop); });
        };

        setUpField (nameField, "Name of the selected clips", [this]
        {
            auto name = nameField.getText();
            if (name != "*")
                applyToClips ("Rename clips", [name] (te::Clip& c) { c.setName (name); });
        });

        setUpField (gainField, "Clip gain in dB (audio clips)", [this]
        {
            auto text = gainField.getText();
            if (text.trim().startsWith ("*") || text.trim().isEmpty())
                return;

            const float db = juce::jlimit (-48.0f, 12.0f, text.getFloatValue());
            applyToClips ("Clip gain", [db] (te::Clip& c) { if (auto a = dynamic_cast<te::AudioClipBase*> (&c)) a->setGainDB (db); });
        });

        for (bool fadeIn : { true, false })
            setUpField (fadeIn ? fadeInField : fadeOutField,
                        fadeIn ? "Fade-in length in seconds, or with ms (audio clips)" : "Fade-out length in seconds, or with ms (audio clips)",
                        [this, fadeIn]
            {
                auto text = (fadeIn ? fadeInField : fadeOutField).getText();
                if (text.trim().startsWith ("*") || text.trim().isEmpty())
                    return;

                const auto length = te::TimeDuration::fromSeconds (juce::jmax (0.0, parseSeconds (text)));
                applyToClips (fadeIn ? "Fade in" : "Fade out", [fadeIn, length] (te::Clip& c)
                {
                    if (auto a = dynamic_cast<te::AudioClipBase*> (&c))
                    {
                        if (fadeIn) a->setFadeIn (length);
                        else        a->setFadeOut (length);
                    }
                });
            });

        setUpField (startField, "Start as bar.beat.tick: moves the clip, keeping its length", [this]
        {
            if (auto t = TempoOps::parsePosition (edit, startField.getText()))
            {
                const auto start = *t;
                applyToClips ("Move clips", [this, start] (te::Clip& c)
                {
                    ClipOps::moveClips (edit, { &c }, start - c.getPosition().getStart(), 0, false);

                    if (auto ct = c.getClipTrack())
                        ClipOps::clearRangeForClip (*ct, c.getEditTimeRange(), { &c });
                });
            }
        });

        auto setEnd = [this] (te::Clip& c, te::TimePosition end)
        {
            const auto before = c.getEditTimeRange();
            ClipOps::trimEnd (c, end);

            if (auto ct = c.getClipTrack())
                ClipOps::clearRangeForClip (*ct, c.getEditTimeRange(), { &c });

            // Cut short: where it had takes, the freed time plays the next take instead of going silent.
            if (auto trimmed = CompOps::revealAfterTrim (c, before); trimmed.get() != &c)
            {
                auto& sm = viewState.selectionManager;
                if (sm.isSelected (&c))
                {
                    sm.deselect (&c);
                    sm.addToSelection (trimmed.get());
                }
            }
        };

        setUpField (endField, "End as bar.beat.tick: trims or extends the end", [this, setEnd]
        {
            if (auto t = TempoOps::parsePosition (edit, endField.getText()))
            {
                const auto end = *t;
                applyToClips ("Trim clips", [setEnd, end] (te::Clip& c) { setEnd (c, end); });
            }
        });

        setUpField (lengthField, "Length as bars.beats.ticks from 0 (1.2.000 is a bar and two beats)", [this, setEnd]
        {
            auto text = lengthField.getText();
            applyToClips ("Clip length", [this, setEnd, text] (te::Clip& c)
            {
                const auto start = c.getPosition().getStart();
                if (auto len = TempoOps::parseLength (edit, start, text))
                    setEnd (c, start + *len);
            });
        });

        colourButton.setTooltip ("Colour of the selected clips");
        colourButton.onClick = [this] { showColourMenu(); };
        addChildComponent (colourButton);

        viewState.selectionManager.addChangeListener (this);
        edit.state.addListener (this);
        refreshNow();
    }

    ClipInfoBar::~ClipInfoBar()
    {
        cancelPendingUpdate();
        edit.state.removeListener (this);
        viewState.selectionManager.removeChangeListener (this);
    }

    void ClipInfoBar::setUpField (juce::Label& l, const juce::String& tooltip, std::function<void()> onChange)
    {
        l.setEditable (true, false, false);
        l.setJustificationType (juce::Justification::centredLeft);
        l.setFont (juce::FontOptions (14.0f));
        l.setColour (juce::Label::textColourId, Palette::text);
        l.setColour (juce::Label::backgroundColourId, Palette::laneBackground);
        l.setColour (juce::Label::outlineColourId, Palette::panelOutline);
        l.setTooltip (tooltip);
        l.onTextChange = [this, onChange = std::move (onChange)]
        {
            onChange();
            refreshNow();   // shows what was actually set (clamped, or refused)
        };
        addChildComponent (l);
    }

    juce::ReferenceCountedArray<te::Clip> ClipInfoBar::getClips() const
    {
        juce::ReferenceCountedArray<te::Clip> clips;

        for (auto c : ClipOps::getSelectedClips (viewState.selectionManager))
            clips.add (c);

        return clips;
    }

    void ClipInfoBar::applyToClips (const juce::String& transaction, std::function<void (te::Clip&)> fn)
    {
        auto clips = getClips();
        if (clips.isEmpty())
            return;

        edit.getUndoManager().beginNewTransaction (transaction);

        for (auto c : clips)
            if (c->state.getParent().isValid())
                fn (*c);
    }

    void ClipInfoBar::valueTreePropertyChanged (juce::ValueTree& v, const juce::Identifier&)
    {
        // The play position is written ~50 times a second; only clips we show matter.
        if (v.hasType (te::IDs::TRANSPORT))
            return;

        for (auto c : ClipOps::getSelectedClips (viewState.selectionManager))
            if (c->state == v)
            {
                triggerAsyncUpdate();
                return;
            }
    }

    void ClipInfoBar::showColourMenu()
    {
        auto clips = getClips();
        if (clips.isEmpty())
            return;

        auto* um = &edit.getUndoManager();
        createColourMenu ([clips, um] (juce::Colour c)
        {
            um->beginNewTransaction ("Clip colour");
            for (auto cl : clips)
                cl->setColour (c);
        }).showMenuAsync (juce::PopupMenu::Options().withTargetComponent (colourButton));
    }

    void ClipInfoBar::refreshNow()
    {
        cancelPendingUpdate();

        auto clips = getClips();
        shownCount = clips.size();
        const bool any = ! clips.isEmpty();

        for (auto* c : std::initializer_list<juce::Component*> { &muteButton, &nameField, &colourButton, &gainField, &fadeInField,
                                                                 &fadeOutField, &loopButton, &startField, &endField, &lengthField })
            c->setVisible (any);

        if (! any)
        {
            repaint();
            return;
        }

        auto show = [] (juce::Label& l, const juce::String& text)
        {
            if (! l.isBeingEdited() && l.getText() != text)
                l.setText (text, juce::dontSendNotification);
        };

        juce::ReferenceCountedArray<te::Clip> audio, loopable;

        for (auto c : clips)
        {
            if (dynamic_cast<te::AudioClipBase*> (c) != nullptr)
                audio.add (c);
            if (ClipOps::canToggleLoop (*c))
                loopable.add (c);
        }

        {
            auto muted = commonValue (clips, [] (te::Clip& c) { return c.isMuted(); });
            muteButton.setToggleState (muted.value_or (false), juce::dontSendNotification);
            muteButton.setButtonText (muted.has_value() ? "Mute" : "Mute *");
        }

        show (nameField, commonValue (clips, [] (te::Clip& c) { return c.getName(); }).value_or ("*"));

        shownColourClip = clips.getFirst();
        colourButton.setColour (juce::TextButton::buttonColourId, clips.getFirst()->getColour());
        colourButton.repaint();

        auto audioText = [&audio] (auto get, auto format)
        {
            if (audio.isEmpty())
                return juce::String();

            auto v = commonValue (audio, get);
            return v.has_value() ? juce::String (format (*v)) : juce::String ("*");
        };

        for (auto* l : { &gainField, &fadeInField, &fadeOutField })
            l->setEnabled (! audio.isEmpty());

        show (gainField, audioText ([] (te::Clip& c) { return static_cast<te::AudioClipBase&> (c).getGainDB(); },
                                    [] (float db) { return juce::String (db, 1) + " dB"; }));
        show (fadeInField, audioText ([] (te::Clip& c) { return static_cast<te::AudioClipBase&> (c).getFadeIn().inSeconds(); }, formatSeconds));
        show (fadeOutField, audioText ([] (te::Clip& c) { return static_cast<te::AudioClipBase&> (c).getFadeOut().inSeconds(); }, formatSeconds));

        loopButton.setEnabled (! loopable.isEmpty());
        {
            auto looping = commonValue (loopable, [] (te::Clip& c) { return c.isLooping(); });
            loopButton.setToggleState (looping.value_or (false), juce::dontSendNotification);
        }

        show (startField, commonValue (clips, [] (te::Clip& c) { return c.getPosition().getStart().inSeconds(); }).has_value()
                              ? TempoOps::formatBarsBeats (edit, clips.getFirst()->getPosition().getStart()) : "*");
        show (endField, commonValue (clips, [] (te::Clip& c) { return c.getPosition().getEnd().inSeconds(); }).has_value()
                            ? TempoOps::formatBarsBeats (edit, clips.getFirst()->getPosition().getEnd()) : "*");
        show (lengthField, commonValue (clips, [] (te::Clip& c) { return c.getPosition().getLength().inSeconds(); }).has_value()
                               ? TempoOps::formatLength (edit, clips.getFirst()->getPosition().getStart(), clips.getFirst()->getPosition().getLength()) : "*");

        repaint();
    }

    void ClipInfoBar::paint (juce::Graphics& g)
    {
        g.fillAll (Palette::panelBackground);
        g.setColour (Palette::panelOutline);
        g.drawHorizontalLine (getHeight() - 1, 0.0f, (float) getWidth());

        g.setFont (juce::FontOptions (11.0f));

        if (shownCount == 0)
        {
            g.setColour (Palette::textDim);
            g.drawText ("Select a clip to see and change its settings here", getLocalBounds().reduced (10, 0), juce::Justification::centredLeft);
            return;
        }

        g.setColour (Palette::textDim);

        for (auto [label, caption] : { std::pair<juce::Component*, const char*> { &nameField, "NAME" },       { &gainField, "GAIN" },
                                       { &fadeInField, "FADE IN" },  { &fadeOutField, "FADE OUT" }, { &startField, "START" },
                                       { &endField, "END" },         { &lengthField, "LENGTH" },    { &colourButton, "COLOUR" } })
            g.drawText (caption, label->getBounds().withY (3).withHeight (captionHeight), juce::Justification::centredLeft);

        if (shownCount > 1)
            g.drawText (juce::String (shownCount) + " clips", getLocalBounds().withTrimmedRight (10), juce::Justification::centredRight);
    }

    void ClipInfoBar::resized()
    {
        auto r = getLocalBounds().reduced (8, 0).withTrimmedTop (captionHeight + 4).withHeight (fieldHeight);

        auto place = [&r] (juce::Component& c, int width, int gap = 8)
        {
            c.setBounds (r.removeFromLeft (width));
            r.removeFromLeft (gap);
        };

        place (muteButton, 62);
        place (nameField, 160);
        place (colourButton, 34, 14);
        place (gainField, 74);
        place (fadeInField, 74);
        place (fadeOutField, 74);
        place (loopButton, 60, 24);
        place (startField, 82);
        place (endField, 82);
        place (lengthField, 82);
    }
}
