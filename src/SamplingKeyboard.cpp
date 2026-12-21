// Jay - sampling keyboard + per-key editor
#include "SamplingKeyboard.h"
#include <climits>

namespace jay
{
    namespace
    {
        const juce::Colour zonePalette[] = {
            juce::Colour (70, 130, 200), juce::Colour (200, 110, 60), juce::Colour (90, 170, 90),
            juce::Colour (170, 90, 170), juce::Colour (60, 170, 170), juce::Colour (190, 160, 60),
            juce::Colour (200, 80, 110), juce::Colour (120, 120, 200) };
        const juce::Colour yellow (255, 220, 40);
    }

    // =========================================================================
    // Keyboard
    // =========================================================================
    SamplingKeyboard::SamplingKeyboard (CaptureSettings& s, juce::MidiKeyboardState& a)
        : settings (s), audition (a)
    {
        setSize ((int) (whiteIndex (128) * whiteW), graphH + keysH);
    }

    int SamplingKeyboard::whiteIndex (int n)
    {
        static const int below[] = { 0, 1, 1, 2, 2, 3, 4, 4, 5, 5, 6, 6 };   // white keys below n in its octave
        return (n / 12) * 7 + below[n % 12];
    }

    juce::Rectangle<float> SamplingKeyboard::keyRect (int n) const
    {
        if (! isBlack (n))
            return { (float) whiteIndex (n) * whiteW, (float) graphH, whiteW, (float) keysH };
        const float bw = whiteW * 0.62f;
        return { (float) whiteIndex (n) * whiteW - bw * 0.5f, (float) graphH, bw, keysH * 0.6f };
    }

    int SamplingKeyboard::xOfNote (int n) const
    {
        return juce::roundToInt (keyRect (juce::jlimit (0, 127, n)).getCentreX());
    }

    float SamplingKeyboard::leftEdge (int n) const
    {
        if (n <= 0) return 0.0f;
        return 0.5f * (float) (xOfNote (n - 1) + xOfNote (n));
    }

    float SamplingKeyboard::rightEdge (int n) const
    {
        if (n >= 127) return (float) getWidth();
        return 0.5f * (float) (xOfNote (n) + xOfNote (n + 1));
    }

    juce::Rectangle<float> SamplingKeyboard::editRect (int n) const
    {
        const auto k = keyRect (n);
        if (! isBlack (n))
        {
            const float w = 19.0f, h = 18.0f;
            return { k.getCentreX() - w * 0.5f, k.getBottom() - 16.0f - h - 4.0f, w, h };
        }
        const float w = 13.0f, h = 16.0f;
        return { k.getCentreX() - w * 0.5f, k.getY() + k.getHeight() * 0.18f, w, h };
    }

    int SamplingKeyboard::noteAtKeys (juce::Point<float> p) const
    {
        if (p.y < (float) graphH) return -1;
        for (int n = 0; n < 128; ++n) if (isBlack (n) && keyRect (n).contains (p)) return n;
        for (int n = 0; n < 128; ++n) if (! isBlack (n) && keyRect (n).contains (p)) return n;
        return -1;
    }

    int SamplingKeyboard::nearestNote (float x) const
    {
        int best = 0;
        for (int n = 1; n < 128; ++n)
            if (std::abs ((float) xOfNote (n) - x) < std::abs ((float) xOfNote (best) - x)) best = n;
        return best;
    }

    int SamplingKeyboard::boundaryAt (juce::Point<float> p, const std::vector<KeyZone>& z) const
    {
        if (p.y >= (float) graphH || z.empty() || settings.noKeyRanges) return INT_MIN;
        if (std::abs (p.x - leftEdge (z.front().lo)) < 6.0f) return 0;
        if (std::abs (p.x - rightEdge (z.back().hi)) < 6.0f) return -1;
        for (size_t i = 1; i < z.size(); ++i)
            if (std::abs (p.x - leftEdge (z[i].lo)) < 6.0f) return (int) i;
        return INT_MIN;
    }

    void SamplingKeyboard::paint (juce::Graphics& g)
    {
        const auto zones = calculateZones (settings);

        // ---- Zone graph --------------------------------------------------------
        g.setColour (juce::Colour (35, 40, 30));
        g.fillRect (0, 0, getWidth(), graphH);
        g.setFont (juce::Font (juce::FontOptions (10.0f)));
        for (int n = 0; n < 128; n += 12)
        {
            const float x = (float) whiteIndex (n) * whiteW;
            g.setColour (juce::Colour (55, 62, 48));
            g.drawVerticalLine ((int) x, 0.0f, (float) graphH);
            g.setColour (juce::Colour (130, 140, 115));
            g.drawText (noteName (n), (int) x + 3, 2, 30, 12, juce::Justification::centredLeft);
        }

        if (zones.empty())
        {
            g.setColour (juce::Colour (170, 180, 150));
            g.setFont (juce::Font (juce::FontOptions (13.0f)));
            g.drawText ("Click keys on the keyboard below to choose what gets sampled",
                        getLocalBounds().withHeight (graphH), juce::Justification::centred);
        }

        for (size_t i = 0; i < zones.size(); ++i)
        {
            const auto& z = zones[i];
            const float x1 = leftEdge (z.lo), x2 = rightEdge (z.hi);
            auto r = juce::Rectangle<float> (x1 + 1.0f, 16.0f, juce::jmax (2.0f, x2 - x1 - 2.0f), (float) graphH - 20.0f);
            const auto c = zonePalette[i % 8];
            g.setColour (c.withAlpha (0.45f));
            g.fillRoundedRectangle (r, 3.0f);
            g.setColour (c.brighter (0.3f));
            g.drawRoundedRectangle (r, 3.0f, 1.0f);

            // root marker
            g.setColour (yellow.withAlpha (0.8f));
            g.fillRect ((float) xOfNote (z.root) - 1.0f, r.getBottom() - 10.0f, 2.0f, 10.0f);

            if (r.getWidth() >= 30.0f)
            {
                int layers = 1;
                for (int k : settings.keys)
                    if (juce::jlimit (0, 127, k + settings.shiftFor (k)) == z.root) layers = (int) settings.layersFor (k).size();
                g.setColour (juce::Colours::white.withAlpha (0.8f));
                g.setFont (juce::Font (juce::FontOptions (9.0f)));
                g.drawFittedText (juce::String (z.lo) + "-" + juce::String (z.hi), r.removeFromTop (14.0f).toNearestInt(), juce::Justification::centred, 1);
                g.setColour (yellow);
                g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
                g.drawFittedText (noteName (z.root) + "\n(" + juce::String (z.root) + ")",
                                  r.withTrimmedBottom (16.0f).toNearestInt(), juce::Justification::centred, 2);
                g.setColour (juce::Colours::white.withAlpha (0.7f));
                g.setFont (juce::Font (juce::FontOptions (9.0f)));
                g.drawFittedText ("x" + juce::String (layers) + " vel", r.removeFromBottom (14.0f).toNearestInt(), juce::Justification::centred, 1);
            }
        }

        if (! settings.noKeyRanges && ! zones.empty())
        {
            g.setColour (yellow);
            auto bar = [&] (float x) { g.fillRoundedRectangle (x - 2.0f, 14.0f, 4.0f, (float) graphH - 16.0f, 1.5f); };
            bar (leftEdge (zones.front().lo));
            bar (rightEdge (zones.back().hi));
            for (size_t i = 1; i < zones.size(); ++i) bar (leftEdge (zones[i].lo));
        }

        // ---- Keys ----------------------------------------------------------------
        auto fillKey = [&] (int n)
        {
            const auto k = keyRect (n);
            const bool sel = settings.keys.count (n) > 0;
            const auto it = settings.overrides.find (n);
            const bool custom = sel && it != settings.overrides.end() && it->second.any();
            if (! isBlack (n))
            {
                g.setColour (custom ? juce::Colour (0, 180, 100) : sel ? juce::Colour (80, 200, 80) : juce::Colour (230, 230, 230));
                g.fillRect (k.withTrimmedRight (0.5f));
                g.setColour (juce::Colour (80, 80, 80));
                g.drawRect (k, 0.5f);
                if (n % 12 == 0)
                {
                    g.setColour (juce::Colours::black);
                    g.setFont (juce::Font (juce::FontOptions (9.0f)));
                    g.drawText (noteName (n), k.withTop (k.getBottom() - 14.0f), juce::Justification::centred);
                }
            }
            else
            {
                g.setColour (custom ? juce::Colour (0, 140, 80) : sel ? juce::Colour (40, 160, 40) : juce::Colour (25, 25, 25));
                g.fillRect (k);
                g.setColour (juce::Colour (10, 10, 10));
                g.drawRect (k, 0.8f);
            }
            if (auditionNote == n)
            {
                g.setColour (juce::Colour (0x6600BCD4));
                g.fillRect (k);
            }

            if (sel)
            {
                const auto e = editRect (n);
                g.setColour (custom ? juce::Colour (220, 180, 60) : juce::Colour (70, 60, 35));
                g.fillRoundedRectangle (e, 3.0f);
                g.setColour (custom ? juce::Colours::black : juce::Colours::white);
                g.setFont (juce::Font (juce::FontOptions (isBlack (n) ? 11.0f : 13.0f, juce::Font::bold)));
                g.drawText ("E", e, juce::Justification::centred);
            }
        };
        for (int n = 0; n < 128; ++n) if (! isBlack (n)) fillKey (n);
        for (int n = 0; n < 128; ++n) if (isBlack (n)) fillKey (n);
    }

    // ---- Mouse ------------------------------------------------------------------
    void SamplingKeyboard::mouseMove (const juce::MouseEvent& e)
    {
        const auto p = e.position;
        const bool onEdge = boundaryAt (p, calculateZones (settings)) != INT_MIN;
        bool onE = false;
        for (int n : settings.keys) onE = onE || editRect (n).contains (p);
        setMouseCursor (onEdge ? juce::MouseCursor::LeftRightResizeCursor
                               : onE ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    }

    void SamplingKeyboard::mouseDown (const juce::MouseEvent& e)
    {
        const auto p = e.position;
        drag = Drag::none;

        if (e.mods.isPopupMenu())
        {
            const int n = noteAtKeys (p);
            if (n >= 0) { drag = Drag::audition; startAudition (n, p.y); }
            return;
        }

        if (const int b = boundaryAt (p, calculateZones (settings)); b != INT_MIN)
        {
            drag = Drag::boundary;
            dragBoundary = b;
            return;
        }

        for (int n : settings.keys)
            if (editRect (n).contains (p))
            {
                if (onEditKey) onEditKey (n, editRect (n).toNearestInt());
                return;
            }

        const int n = noteAtKeys (p);
        if (n < 0) return;
        const bool on = settings.keys.count (n) == 0;
        drag = on ? Drag::select : Drag::deselect;
        lastNote = n;
        setKey (n, on);
    }

    void SamplingKeyboard::mouseDrag (const juce::MouseEvent& e)
    {
        const auto p = e.position;
        if (drag == Drag::audition)
        {
            const int n = noteAtKeys (p);
            const auto now = juce::Time::getMillisecondCounter();
            if (n >= 0 && n != auditionNote && now - lastAuditionMs >= 50)
            {
                stopAudition();
                startAudition (n, p.y);
            }
            return;
        }
        if (drag == Drag::boundary)
        {
            int best = 0;
            for (int n = 1; n < 128; ++n)
            {
                const float edge = dragBoundary == -1 ? rightEdge (n) : leftEdge (n);
                const float bestEdge = dragBoundary == -1 ? rightEdge (best) : leftEdge (best);
                if (std::abs (edge - p.x) < std::abs (bestEdge - p.x)) best = n;
            }
            if (settings.boundaries[dragBoundary] != best || ! settings.boundaries.count (dragBoundary))
            {
                settings.boundaries[dragBoundary] = best;
                changed();
            }
            return;
        }
        if (drag == Drag::select || drag == Drag::deselect)
        {
            const int n = noteAtKeys (p);
            if (n >= 0 && n != lastNote)
            {
                lastNote = n;
                setKey (n, drag == Drag::select);
            }
        }
    }

    void SamplingKeyboard::mouseUp (const juce::MouseEvent&)
    {
        stopAudition();
        drag = Drag::none;
        lastNote = -1;
    }

    void SamplingKeyboard::setKey (int n, bool on)
    {
        auto k = settings.keys;
        if (on && isDemo() && (int) k.size() >= demoMaxKeys && k.count (n) == 0)
        {
            if (onDemoLimit) onDemoLimit();
            return;
        }
        if (on) k.insert (n); else k.erase (n);
        if (k == settings.keys) return;
        settings.setKeys (k);
        changed();
    }

    void SamplingKeyboard::startAudition (int n, float y)
    {
        const auto k = keyRect (n);
        const float t = juce::jlimit (0.0f, 1.0f, (y - k.getY()) / k.getHeight());
        audition.noteOn (settings.midiChannel, n, juce::jlimit (0.01f, 1.0f, (1.0f + t * 126.0f) / 127.0f));
        auditionNote = n;
        lastAuditionMs = juce::Time::getMillisecondCounter();
        repaint();
    }

    void SamplingKeyboard::stopAudition()
    {
        if (auditionNote < 0) return;
        audition.noteOff (settings.midiChannel, auditionNote, 0.0f);
        auditionNote = -1;
        repaint();
    }

    void SamplingKeyboard::changed()
    {
        repaint();
        if (onChange) onChange();
    }

    // =========================================================================
    // Per-key editor
    // =========================================================================
    namespace
    {
        void styleToggle (juce::ToggleButton& t)
        {
            t.setColour (juce::ToggleButton::textColourId, colours::gold);
            t.setColour (juce::ToggleButton::tickColourId, colours::gold);
        }

        void styleSlider (juce::Slider& s, double mn, double mx, double step)
        {
            s.setSliderStyle (juce::Slider::LinearHorizontal);
            s.setScrollWheelEnabled (false);   // the wheel only scrolls
            s.setRange (mn, mx, step);
            s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 56, 18);
        }

        constexpr int panelW = 380, rowH = 26, pad = 12;

        juce::String describeLayers (const std::vector<VelRange>& v)
        {
            juce::StringArray s;
            for (auto& l : v) s.add (juce::String (l.lo) + "-" + juce::String (l.hi));
            return s.joinIntoString (",  ");
        }
    }

    // =========================================================================
    // Velocity layer rows - shared by the E panel and the global Edit panel
    // =========================================================================
    VelocityLayersEditor::VelocityLayersEditor (Getter g, Setter s, std::function<void()> h)
        : get (std::move (g)), set (std::move (s)), onHeightChange (std::move (h))
    {
        headLo.setText ("Lowest velocity", juce::dontSendNotification);
        headHi.setText ("Highest  (recorded at)", juce::dontSendNotification);
        for (auto* l : { &headLo, &headHi })
        {
            l->setFont (juce::Font (juce::FontOptions (11.0f)));
            l->setColour (juce::Label::textColourId, colours::textDim);
            addAndMakeVisible (l);
        }

        addLayer.setTooltip ("Split the top layer in two");
        addLayer.onClick = [this]
        {
            auto l = get();
            if (l.size() >= 8) return;
            if (! l.empty() && l.back().hi - l.back().lo >= 1)
            {
                auto& top = l.back();
                const int mid = (top.lo + top.hi) / 2;
                const VelRange upper { mid + 1, top.hi };
                top.hi = mid;
                l.push_back (upper);
            }
            else l = evenLayers ((int) l.size() + 1);
            set (l);
            rebuild();
        };
        evenSplit.setTooltip ("Spread the layers evenly over velocities 1 to 127");
        evenSplit.onClick = [this]
        {
            set (evenLayers (juce::jmax (1, (int) get().size())));
            rebuild();
        };
        addAndMakeVisible (addLayer);
        addAndMakeVisible (evenSplit);
    }

    void VelocityLayersEditor::rebuild()
    {
        rows.clear();
        const auto layers = get();
        for (size_t i = 0; i < layers.size(); ++i)
        {
            auto* r = rows.add (new LayerRow());
            r->label.setText ("L" + juce::String ((int) i + 1), juce::dontSendNotification);
            r->label.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
            r->label.setColour (juce::Label::textColourId, colours::text);
            for (auto* s : { &r->lo, &r->hi })
            {
                styleSlider (*s, 1, 127, 1);
                s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 34, 18);
            }
            r->lo.setValue (layers[i].lo, juce::dontSendNotification);
            r->hi.setValue (layers[i].hi, juce::dontSendNotification);
            r->lo.setTooltip ("Lowest velocity of this layer");
            r->hi.setTooltip ("Highest velocity - the layer is recorded at this velocity");
            auto update = [this, i, r]
            {
                auto l = get();
                if (i >= l.size()) return;
                const int a = (int) r->lo.getValue(), b = (int) r->hi.getValue();
                l[i] = { juce::jmin (a, b), juce::jmax (a, b) };
                set (l);
            };
            r->lo.onValueChange = update;
            r->hi.onValueChange = update;
            r->remove.setColour (juce::TextButton::buttonColourId, colours::red.darker (0.4f));
            r->remove.setTooltip ("Remove this layer");
            r->remove.setEnabled (layers.size() > 1);
            r->remove.onClick = [this, i]
            {
                juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<VelocityLayersEditor> (this), i]
                {
                    if (sp == nullptr) return;
                    auto l = sp->get();
                    if (l.size() <= 1 || i >= l.size()) return;
                    l.erase (l.begin() + (long) i);
                    sp->set (l);
                    sp->rebuild();
                });
            };
            for (auto* c : std::initializer_list<juce::Component*> { &r->label, &r->lo, &r->hi, &r->remove })
                addAndMakeVisible (c);
        }
        addLayer.setEnabled (layers.size() < 8);
        setSize (getWidth(), idealHeight());
        resized();
        if (onHeightChange) onHeightChange();
    }

    int VelocityLayersEditor::idealHeight() const
    {
        return 16 + rows.size() * (rowH - 2) + rowH;
    }

    void VelocityLayersEditor::resized()
    {
        auto r = getLocalBounds();
        auto columns = [] (juce::Rectangle<int> ln, juce::Rectangle<int>& label, juce::Rectangle<int>& lo,
                           juce::Rectangle<int>& hi, juce::Rectangle<int>& x)
        {
            label = ln.removeFromLeft (26);
            x = ln.removeFromRight (24);
            ln.removeFromRight (4);
            const int w = ln.getWidth() / 2;
            lo = ln.removeFromLeft (w);
            hi = ln;
        };
        juce::Rectangle<int> a, lo, hi, x;
        columns (r.removeFromTop (16), a, lo, hi, x);
        headLo.setBounds (lo);
        headHi.setBounds (hi);
        for (auto* row : rows)
        {
            columns (r.removeFromTop (rowH - 2), a, lo, hi, x);
            row->label.setBounds (a);
            row->lo.setBounds (lo);
            row->hi.setBounds (hi);
            row->remove.setBounds (x.reduced (0, 2));
        }
        auto ln = r.removeFromTop (rowH).withTrimmedLeft (26);
        addLayer.setBounds (ln.removeFromLeft (80).reduced (0, 2));
        ln.removeFromLeft (6);
        evenSplit.setBounds (ln.removeFromLeft (90).reduced (0, 2));
    }

    // =========================================================================
    // The E panel
    // =========================================================================
    KeyEditPanel::KeyEditPanel (CaptureSettings& s, int n, std::function<void()> cb)
        : settings (s), note (n), onChange (std::move (cb)),
          velEditor ([this]
                     {
                         auto it = settings.overrides.find (note);
                         return it != settings.overrides.end() ? it->second.layers : std::vector<VelRange>();
                     },
                     [this] (std::vector<VelRange> v) { ov().layers = std::move (v); changed(); },
                     [this] { layoutAndSize(); })
    {
        for (auto* t : { &velToggle, &durToggle, &shiftToggle })
        {
            styleToggle (*t);
            addAndMakeVisible (t);
        }

        velToggle.setTooltip ("This key gets its own velocity layers instead of the ones on the Settings tab");
        velToggle.onClick = [this]
        {
            auto& o = ov();
            o.customVel = velToggle.getToggleState();
            if (o.customVel && o.layers.size() == 1 && o.layers[0].lo == 1 && o.layers[0].hi == 127)
                o.layers = settings.globalLayers();   // start from the global layers
            refresh();
            changed();
        };
        addChildComponent (velEditor);
        velInfo.setFont (juce::Font (juce::FontOptions (11.5f)));
        velInfo.setColour (juce::Label::textColourId, colours::textDim);
        addChildComponent (velInfo);

        durToggle.onClick = [this] { ov().customDur = durToggle.getToggleState(); refresh(); changed(); };
        durMode.onClick = [this] { if (! isDemo()) { ov().durInBars = ! ov().durInBars; refresh(); changed(); } };
        durMode.setTooltip (isDemo() ? "Length in seconds (bars, at the capture tempo, need a registered Jay)"
                                     : "Length in seconds, or in bars at the capture tempo");
        styleSlider (durSlider, 0.1, 30.0, 0.1);
        durSlider.onValueChange = [this]
        {
            auto& o = ov();
            if (o.durInBars) o.durBars = (float) durSlider.getValue();
            else             o.durSec = (float) durSlider.getValue();
            changed();
        };
        addChildComponent (durMode);
        addChildComponent (durSlider);

        shiftToggle.setTooltip ("Play this key on the synth, but place the sample on another key");
        shiftToggle.onClick = [this] { ov().customShift = shiftToggle.getToggleState(); refresh(); changed(); };
        styleSlider (shiftSlider, -48, 48, 1);
        shiftSlider.onValueChange = [this] { ov().shift = (int) shiftSlider.getValue(); refresh(); changed(); };
        addChildComponent (shiftSlider);
        shiftInfo.setFont (juce::Font (juce::FontOptions (11.5f)));
        shiftInfo.setColour (juce::Label::textColourId, colours::textDim);
        addChildComponent (shiftInfo);

        nameLabel.setText ("File name", juce::dontSendNotification);
        nameLabel.setFont (juce::Font (juce::FontOptions (12.5f)));
        addAndMakeVisible (nameLabel);
        nameEdit.setTextToShowWhenEmpty (fileSafe (settings.name) + "_" + noteName (note).replace ("#", "s") + "  (default)", colours::textDim);
        nameEdit.onTextChange = [this] { ov().name = nameEdit.getText(); changed(); };
        addAndMakeVisible (nameEdit);

        resetBtn.setColour (juce::TextButton::buttonColourId, colours::red.darker (0.4f));
        resetBtn.onClick = [this]
        {
            settings.overrides.erase (note);
            refresh();
            changed();
        };
        addAndMakeVisible (resetBtn);

        refresh();
    }

    KeyOverride& KeyEditPanel::ov() { return settings.overrides[note]; }

    void KeyEditPanel::refresh()
    {
        const auto it = settings.overrides.find (note);
        KeyOverride o = it != settings.overrides.end() ? it->second : KeyOverride();

        velToggle.setToggleState (o.customVel, juce::dontSendNotification);
        durToggle.setToggleState (o.customDur, juce::dontSendNotification);
        shiftToggle.setToggleState (o.customShift, juce::dontSendNotification);

        velEditor.setVisible (o.customVel);
        velInfo.setVisible (! o.customVel);
        const auto g = settings.globalLayers();
        velInfo.setText (g.size() == 1 ? juce::String ("Follows the Settings tab: one layer")
                                       : "Follows the Settings tab: " + describeLayers (g), juce::dontSendNotification);

        if (isDemo() && o.durInBars)                       // the demo: seconds only
        {
            o.durInBars = false;
            if (it != settings.overrides.end()) it->second.durInBars = false;
        }
        durMode.setEnabled (! isDemo());
        durMode.setButtonText (o.durInBars ? "Bars" : "Seconds");
        if (o.durInBars) { durSlider.setRange (0.25, 16.0, 0.25); durSlider.setTextValueSuffix (" bars"); durSlider.setValue (o.durBars, juce::dontSendNotification); }
        else             { durSlider.setRange (0.1, 30.0, 0.1);   durSlider.setTextValueSuffix (" s");    durSlider.setValue (o.durSec, juce::dontSendNotification); }
        durMode.setVisible (o.customDur);
        durSlider.setVisible (o.customDur);

        shiftSlider.setValue (o.shift, juce::dontSendNotification);
        shiftSlider.setVisible (o.customShift);
        const int placed = juce::jlimit (0, 127, note + o.shift);
        shiftInfo.setText ("Played as " + noteName (note) + " (" + juce::String (note) + "), placed on "
                           + noteName (placed) + " (" + juce::String (placed) + ")", juce::dontSendNotification);
        shiftInfo.setVisible (o.customShift);

        if (nameEdit.getText() != o.name) nameEdit.setText (o.name, juce::dontSendNotification);
        if (o.customVel) velEditor.rebuild();
        layoutAndSize();
    }

    void KeyEditPanel::layoutAndSize()
    {
        int h = pad + 26 + 6;                                   // title
        h += rowH;                                              // velocity toggle
        h += velEditor.isVisible() ? velEditor.idealHeight() : 18;
        h += 6 + rowH + (durToggle.getToggleState() ? rowH : 0);
        h += 6 + rowH + (shiftToggle.getToggleState() ? rowH + 18 : 0);
        h += 10 + rowH + 8 + rowH + pad;
        setSize (panelW, h);
        resized();
        repaint();
    }

    void KeyEditPanel::resized()
    {
        auto r = getLocalBounds().reduced (pad);
        r.removeFromTop (26 + 6);

        velToggle.setBounds (r.removeFromTop (rowH));
        if (velEditor.isVisible()) velEditor.setBounds (r.removeFromTop (velEditor.idealHeight()).withTrimmedLeft (20));
        else                       velInfo.setBounds (r.removeFromTop (18).withTrimmedLeft (20));

        r.removeFromTop (6);
        durToggle.setBounds (r.removeFromTop (rowH));
        if (durToggle.getToggleState())
        {
            auto ln = r.removeFromTop (rowH).withTrimmedLeft (20);
            durMode.setBounds (ln.removeFromLeft (70).reduced (0, 2));
            ln.removeFromLeft (6);
            durSlider.setBounds (ln);
        }

        r.removeFromTop (6);
        shiftToggle.setBounds (r.removeFromTop (rowH));
        if (shiftToggle.getToggleState())
        {
            shiftSlider.setBounds (r.removeFromTop (rowH).withTrimmedLeft (20));
            shiftInfo.setBounds (r.removeFromTop (18).withTrimmedLeft (20));
        }

        r.removeFromTop (10);
        {
            auto ln = r.removeFromTop (rowH);
            nameLabel.setBounds (ln.removeFromLeft (70));
            nameEdit.setBounds (ln.reduced (0, 1));
        }
        r.removeFromTop (8);
        resetBtn.setBounds (r.removeFromTop (rowH).withSizeKeepingCentre (130, rowH - 2));
    }

    void KeyEditPanel::paint (juce::Graphics& g)
    {
        g.setColour (juce::Colour (220, 180, 60));
        g.setFont (juce::Font (juce::FontOptions (14.0f, juce::Font::bold)));
        g.drawText ("Key " + noteName (note) + " (" + juce::String (note) + ")", pad, pad, getWidth() - 2 * pad, 22,
                    juce::Justification::centredLeft);
        g.setColour (colours::textDim);
        g.setFont (juce::Font (juce::FontOptions (11.0f)));
        g.drawText ("Anything not ticked follows the Settings tab", pad, pad, getWidth() - 2 * pad, 22,
                    juce::Justification::centredRight);
    }

    void KeyEditPanel::changed()
    {
        if (onChange) onChange();
    }

    // =========================================================================
    // The global velocity layers panel (Settings tab, Edit)
    // =========================================================================
    GlobalVelocityPanel::GlobalVelocityPanel (CaptureSettings& s, std::function<void()> cb)
        : settings (s), onChange (std::move (cb)),
          editor ([this] { return settings.globalLayers(); },
                  [this] (std::vector<VelRange> v) { settings.setGlobalLayers (std::move (v)); layoutAndSize(); if (onChange) onChange(); },
                  [this] { layoutAndSize(); })
    {
        addAndMakeVisible (editor);
        info.setFont (juce::Font (juce::FontOptions (11.5f)));
        info.setColour (juce::Label::textColourId, colours::textDim);
        info.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (info);
        editor.rebuild();
    }

    void GlobalVelocityPanel::layoutAndSize()
    {
        juce::StringArray own;
        for (int k : settings.keys)
            if (auto it = settings.overrides.find (k); it != settings.overrides.end() && it->second.customVel)
                own.add (noteName (k));
        info.setText (own.isEmpty() ? juce::String ("Every chosen key is recorded with these layers.")
                                    : "Every chosen key uses these layers, except the ones with their own (E): "
                                          + own.joinIntoString (", ") + ".",
                      juce::dontSendNotification);
        setSize (panelW, pad + 26 + 6 + editor.idealHeight() + 8 + 34 + pad);
        resized();
        repaint();
    }

    void GlobalVelocityPanel::resized()
    {
        auto r = getLocalBounds().reduced (pad);
        r.removeFromTop (26 + 6);
        editor.setBounds (r.removeFromTop (editor.idealHeight()));
        r.removeFromTop (8);
        info.setBounds (r.removeFromTop (34));
    }

    void GlobalVelocityPanel::paint (juce::Graphics& g)
    {
        g.setColour (juce::Colour (220, 180, 60));
        g.setFont (juce::Font (juce::FontOptions (14.0f, juce::Font::bold)));
        g.drawText ("Velocity layers - all keys", pad, pad, getWidth() - 2 * pad, 22, juce::Justification::centredLeft);
    }
}
