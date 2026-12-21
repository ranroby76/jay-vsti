// Jay - the Play tab's Cayman look (see CaymanLook.h)
#include "CaymanLook.h"
#include "BinaryData.h"
#include <map>

namespace jay::cay
{
    using Rect = juce::Rectangle<float>;
    using juce::Colour;
    using juce::Graphics;
    using juce::Justification;

    namespace
    {
        const float pi = juce::MathConstants<float>::pi;

        juce::Point<float> polar (juce::Point<float> c, float r, float degrees)
        {
            const auto a = juce::degreesToRadians (degrees);
            return { c.x + r * std::sin (a), c.y - r * std::cos (a) };
        }

        // Never destroyed: a static's destructor runs after JUCE has shut down, and a typeface let go
        // then crashes the host as it closes (Cayman learnt this). The process takes them back.
        juce::Typeface::Ptr face (const void* data, int size)
        {
            static juce::CriticalSection lock;
            static auto& made = *new std::map<const void*, juce::Typeface::Ptr>();
            const juce::ScopedLock l (lock);
            if (auto it = made.find (data); it != made.end()) return it->second;
            auto tf = juce::Typeface::createSystemTypefaceFor (data, (size_t) size);
            made[data] = tf;
            return tf;
        }

        // Machined metal: a conic gradient as thin wedges; its highlights stay where the light is
        void fillConicMetal (Graphics& g, Rect r, float fromDegrees)
        {
            static const struct { float pos; juce::uint32 argb; } stops[] = {
                { 0.00f, 0xff7d8086 }, { 0.10f, 0xfff2f3f5 }, { 0.24f, 0xff6a6d73 }, { 0.38f, 0xffcfd1d5 },
                { 0.52f, 0xff55585d }, { 0.68f, 0xffe6e7e9 }, { 0.84f, 0xff6f7277 }, { 1.00f, 0xff7d8086 } };
            const int n = 96;
            const auto from = juce::degreesToRadians (fromDegrees);
            for (int k = 0; k < n; ++k)
            {
                const float t = ((float) k + 0.5f) / (float) n;
                int s = 0; while (s < 6 && t > stops[s + 1].pos) ++s;
                const float u = (t - stops[s].pos) / (stops[s + 1].pos - stops[s].pos);
                g.setColour (Colour (stops[s].argb).interpolatedWith (Colour (stops[s + 1].argb), u));
                juce::Path p;
                p.addPieSegment (r, from + 2.0f * pi * (float) k / (float) n, from + 2.0f * pi * (float) (k + 1) / (float) n + 0.012f, 0.0f);
                g.fillPath (p);
            }
        }

        void roundShadow (Graphics& g, juce::Point<float> c, float reach, float alpha)
        {
            juce::ColourGradient grad (juce::Colours::black.withAlpha (alpha), c.x, c.y, juce::Colours::transparentBlack, c.x + reach, c.y, true);
            grad.addColour (0.55, juce::Colours::black.withAlpha (alpha * 0.62f));
            g.setGradientFill (grad);
            g.fillEllipse (Rect (reach * 2.0f, reach * 2.0f).withCentre (c));
        }

        // The plate's grain. A software image: a GPU image held in a static is freed as the DLL
        // unloads, which can hang the graphics driver (and the DAW) - Cayman's lesson again.
        const juce::Image& noise()
        {
            static const juce::Image img = []
            {
                juce::Image n (juce::Image::ARGB, 96, 96, true, juce::SoftwareImageType());
                juce::Random rng (1234);
                for (int i = 0; i < 1100; ++i)
                    n.setPixelAt (rng.nextInt (96), rng.nextInt (96), (i & 1) ? Colour (0x12ffffff) : Colour (0x1a000000));
                return n;
            }();
            return img;
        }

        Colour markColour (Mark m)
        {
            switch (m)
            {
                case Mark::amber: return tok::markAmber;
                case Mark::steel: return tok::markSteel;
                case Mark::slate: break;
            }
            return tok::markSlate;
        }
    }

    juce::Font barlow (float height, bool bold, float kerning)
    {
        auto tf = bold ? face (BinaryData::Barlow_CondensedBold_ttf, BinaryData::Barlow_CondensedBold_ttfSize)
                       : face (BinaryData::Barlow_CondensedRegular_ttf, BinaryData::Barlow_CondensedRegular_ttfSize);
        return juce::Font (juce::FontOptions (tf).withHeight (height)).withExtraKerningFactor (kerning);
    }

    juce::Font mono (float height)
    {
        return juce::Font (juce::FontOptions (face (BinaryData::Share_Tech_MonoRegular_ttf, BinaryData::Share_Tech_MonoRegular_ttfSize))
                               .withHeight (height));
    }

    void silkText (Graphics& g, const juce::String& text, Rect area, float size, Colour colour, float kerning, Justification just, bool bold)
    {
        g.setFont (barlow (size, bold, kerning));
        g.setColour (colour);
        g.drawText (text, area, just, false);
    }

    // =========================================================================
    // The plate
    // =========================================================================
    Colour plateColourAt (float y, float height)
    {
        const auto t = juce::jlimit (0.0f, 1.0f, y / height);
        return t < 0.42f ? tok::enamelTop.interpolatedWith (tok::enamelMid, t / 0.42f)
                         : tok::enamelMid.interpolatedWith (tok::enamelBot, (t - 0.42f) / 0.58f);
    }

    void drawPlate (Graphics& g, Rect plate)
    {
        juce::ColourGradient pg (tok::enamelTop, 0.0f, plate.getY(), tok::enamelBot, 0.0f, plate.getBottom(), false);
        pg.addColour (0.42, tok::enamelMid);
        g.setGradientFill (pg);
        g.fillRect (plate);
        g.setFillType (juce::FillType (noise(), juce::AffineTransform::translation (plate.getX(), plate.getY())));
        g.fillRect (plate);
        g.setColour (juce::Colours::white.withAlpha (0.20f)); g.fillRect (plate.withHeight (1.0f));
        g.setColour (juce::Colours::white.withAlpha (0.08f)); g.fillRect (plate.withWidth (1.0f));
        g.setColour (juce::Colours::black.withAlpha (0.40f)); g.fillRect (plate.withX (plate.getRight() - 1.0f).withWidth (1.0f));
        g.setColour (juce::Colours::black.withAlpha (0.35f)); g.fillRect (plate.withY (plate.getBottom() - 1.0f).withHeight (1.0f));

        // four screws
        for (auto c : { juce::Point<float> (plate.getX() + 9.0f, plate.getY() + 9.0f), juce::Point<float> (plate.getRight() - 9.0f, plate.getY() + 9.0f),
                        juce::Point<float> (plate.getX() + 9.0f, plate.getBottom() - 9.0f), juce::Point<float> (plate.getRight() - 9.0f, plate.getBottom() - 9.0f) })
        {
            const auto s = Rect (11.0f, 11.0f).withCentre (c);
            roundShadow (g, c.translated (1.2f, 2.0f), 9.0f, 0.55f);
            fillConicMetal (g, s, 40.0f);
            g.setColour (Colour (0xff2a2c2f));
            g.drawLine (juce::Line<float> (polar (c, 4.0f, 58.0f), polar (c, 4.0f, 238.0f)), 1.6f);
        }
    }

    void drawSection (Graphics& g, Rect r, const juce::String& title, float plateHeight)
    {
        g.setColour (tok::silkLine);
        g.drawRoundedRectangle (r, 6.0f, 1.5f);
        const auto f = barlow (12.5f, true, 0.3f);
        const float tw = juce::GlyphArrangement::getStringWidth (f, title) + 18.0f;
        const auto band = Rect (tw, 18.0f).withCentre ({ r.getCentreX(), r.getY() });
        g.setColour (plateColourAt (r.getY(), plateHeight));
        g.fillRect (band);
        silkText (g, title, band, 12.5f, tok::silk, 0.3f);
    }

    void drawGlass (Graphics& g, const juce::Path& glass)
    {
        const juce::PathStrokeType bezel (4.0f, juce::PathStrokeType::curved);
        g.setColour (juce::Colours::white.withAlpha (0.16f));
        g.strokePath (glass, bezel, juce::AffineTransform::translation (0.0f, 1.2f));
        g.setColour (Colour (0xff0b0c0d));
        g.strokePath (glass, bezel);
        const auto area = glass.getBounds();
        g.setGradientFill (juce::ColourGradient (tok::glassTop, 0.0f, area.getY(), tok::glassBot, 0.0f, area.getBottom(), false));
        g.fillPath (glass);
    }

    void glassText (Graphics& g, const juce::String& text, Rect area, float size, Justification just)
    {
        silkText (g, text, area, size, tok::yellow.withAlpha (0.62f), 0.3f, just);
    }

    // =========================================================================
    // Knob
    // =========================================================================
    Knob::Metrics Knob::metrics (Size s)
    {
        switch (s)
        {
            case Size::large: return { 28.0f, 37.0f, 46, 44, 105 };
            case Size::mini:  return { 14.0f, 19.0f, 30, 33, 78 };
            case Size::small: break;
        }
        return { 20.0f, 27.0f, 46, 44, 105 };
    }

    Knob::Knob()
    {
        setScrollWheelEnabled (false);   // the mouse wheel only scrolls, it never turns a knob
        setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        setRotaryParameters (pi * 1.25f, pi * 2.75f, true);
        setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        setMouseDragSensitivity (220);
    }

    void Knob::setLook (Mark m, Size s, juce::StringArray sc, int stepCount)
    {
        mark = m; size = s; scale = std::move (sc); steps = stepCount;
        base = {};
        repaint();
    }

    bool Knob::hitTest (int x, int y)
    {
        return centre().getDistanceFrom ({ (float) x, (float) y }) <= discRadius() + 6.0f;
    }

    void Knob::refreshModulation()
    {
        const float now = modulation != nullptr ? modulation() : 0.0f;
        if (std::abs (now - shownMod) > 0.002f) { shownMod = now; repaint(); }
    }

    juce::Image Knob::render (float ps) const
    {
        const int w = juce::jmax (1, juce::roundToInt ((float) getWidth() * ps)), h = juce::jmax (1, juce::roundToInt ((float) getHeight() * ps));
        juce::Image img (juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
        Graphics g (img);
        g.addTransform (juce::AffineTransform::scale (ps));

        const auto c = centre();
        const float r = skirtRadius(), discR = discRadius(), rc = r * 0.66f;
        const bool mini = size == Size::mini;

        // the marker disc: printed on the plate, a thin dark edge
        const auto disc = Rect (2 * discR, 2 * discR).withCentre (c);
        g.setColour (markColour (mark)); g.fillEllipse (disc);
        g.setColour (juce::Colours::black.withAlpha (0.35f)); g.drawEllipse (disc.reduced (0.5f), 1.0f);
        g.setColour (juce::Colours::white.withAlpha (0.10f)); g.drawEllipse (disc.reduced (1.6f), 0.8f);

        // the scale: ticks round the disc, the printed values beyond them
        g.setColour (tok::silk.withAlpha (0.85f));
        const int ticks = steps > 0 ? steps + 1 : 11;
        const float tick = mini ? 5.5f : 7.5f;
        for (int k = 0; k < ticks; ++k)
        {
            const float a = -135.0f + 270.0f * (float) k / (float) (ticks - 1);
            g.drawLine (juce::Line<float> (polar (c, discR + 2.5f, a), polar (c, discR + tick, a)), mini ? 1.2f : 1.4f);
        }
        g.setFont (barlow (mini ? 9.0f : 10.0f, true, 0.02f));
        g.setColour (tok::silkDim);
        const float labelR = discR + (mini ? 10.5f : size == Size::large ? 11.5f : 13.5f);
        for (int i = 0; i < scale.size(); ++i)
        {
            if (scale[i].isEmpty()) continue;
            const float a = scale.size() == 1 ? 0.0f : -135.0f + 270.0f * (float) i / (float) (scale.size() - 1);
            g.drawText (scale[i], Rect (50.0f, 12.0f).withCentre (polar (c, labelR, a)), Justification::centred, false);
        }

        // cast shadow: long and soft, then tight where it sits
        roundShadow (g, c + juce::Point<float> (r * 0.26f, r * 0.46f), r * 1.42f, 0.62f);
        roundShadow (g, c + juce::Point<float> (r * 0.08f, r * 0.16f), r * 1.16f, 0.60f);

        // the skirt: dark, knurled, lit from the upper left
        const auto skirt = Rect (2 * r, 2 * r).withCentre (c);
        g.setColour (Colour (0xff3d4045)); g.fillEllipse (skirt);
        {
            juce::Path ridges;
            for (float a = 0.0f; a < 360.0f; a += 6.0f)
                ridges.addPieSegment (skirt, juce::degreesToRadians (a), juce::degreesToRadians (a + 3.0f), 0.0f);
            g.setColour (Colour (0xff62666c)); g.fillPath (ridges);
        }
        {
            juce::ColourGradient lit (juce::Colours::white.withAlpha (0.22f), c.x - r * 0.7f, c.y - r * 0.7f,
                                      juce::Colours::black.withAlpha (0.42f), c.x + r * 0.7f, c.y + r * 0.7f, false);
            lit.addColour (0.5, juce::Colours::transparentBlack);
            g.setGradientFill (lit); g.fillEllipse (skirt);
            g.setColour (juce::Colours::black.withAlpha (0.55f)); g.drawEllipse (skirt.reduced (0.4f), 0.9f);
        }

        // the cap in a shallow well: a dark ring, then machined metal
        const auto capRect = Rect (2 * rc, 2 * rc).withCentre (c);
        g.setColour (juce::Colours::black.withAlpha (0.55f)); g.fillEllipse (capRect.expanded (2.2f).translated (0.6f, 1.2f));
        fillConicMetal (g, capRect, 20.0f);
        {
            juce::ColourGradient bevel (juce::Colours::white.withAlpha (0.55f), c.x - rc * 0.7f, c.y - rc * 0.7f,
                                        juce::Colours::black.withAlpha (0.45f), c.x + rc * 0.7f, c.y + rc * 0.7f, false);
            bevel.addColour (0.5, juce::Colours::transparentWhite);
            g.setGradientFill (bevel);
            g.drawEllipse (capRect.reduced (0.8f), 1.5f);
        }
        return img;
    }

    void Knob::paint (Graphics& g)
    {
        const float ps = juce::jmax (1.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
        if (! base.isValid() || std::abs (ps - baseScale) > 0.01f)
        {
            base = render (ps);
            baseScale = ps;
        }

        if (! isEnabled()) g.beginTransparencyLayer (0.4f);
        g.drawImage (base, getLocalBounds().toFloat());

        const auto c = centre();
        const float r = skirtRadius(), rc = r * 0.66f, discR = discRadius();
        const float set = (float) valueToProportionOfLength (getValue());
        const bool moved = std::abs (shownMod) > 0.002f;
        const float a = -135.0f + 270.0f * juce::jlimit (0.0f, 1.0f, set + (moved ? shownMod : 0.0f));

        // while the matrix moves it: a white notch on the disc where the knob is set
        if (moved)
        {
            const float at = -135.0f + 270.0f * set;
            g.setColour (juce::Colours::white.withAlpha (0.92f));
            g.drawLine (juce::Line<float> (polar (c, r + 1.0f, at), polar (c, discR - 0.5f, at)), 2.2f);
        }

        // the pointer: a dark line across the cap, a white index on the skirt
        juce::Path line;
        line.startNewSubPath (polar (c, rc * 0.18f, a));
        line.lineTo (polar (c, rc * 0.94f, a));
        g.setColour (Colour (0xff18191b));
        g.strokePath (line, juce::PathStrokeType (size == Size::large ? 3.2f : size == Size::mini ? 2.0f : 2.6f,
                                                  juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        juce::Path index;
        index.startNewSubPath (polar (c, rc + 3.0f, a));
        index.lineTo (polar (c, r - 1.5f, a));
        g.setColour (Colour (0xfffbf8f0));
        g.strokePath (index, juce::PathStrokeType (size == Size::mini ? 1.8f : 2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // gloss over the cap
        const auto capRect = Rect (2 * rc, 2 * rc).withCentre (c);
        const auto lp = c + juce::Point<float> (-0.30f * rc, -0.44f * rc);
        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.30f), lp.x, lp.y,
                                                 juce::Colours::white.withAlpha (0.0f), lp.x + rc * 0.9f, lp.y, true));
        g.fillEllipse (capRect);

        // the caption (or what it is set to, for a knob that picks), the value while it's under the mouse
        const auto m = metrics (size);
        const auto captionArea = Rect (0.0f, (float) (m.centreY + m.captionDrop), (float) getWidth(), 15.0f);
        if ((isMouseOverOrDragging() && isEnabled()) || namesValue)
        {
            g.setFont (namesValue ? barlow (size == Size::mini ? 12.0f : 13.0f, true, 0.12f) : mono (size == Size::mini ? 13.0f : 14.0f));
            g.setColour (namesValue ? tok::yellow : tok::cream);
            g.drawFittedText (getTextFromValue (getValue()), captionArea.toNearestInt(), Justification::centred, 1, 0.75f);
        }
        else
        {
            g.setFont (barlow (size == Size::mini ? 11.5f : 12.5f, true, 0.2f));
            g.setColour (tok::silk);
            g.drawFittedText (caption, captionArea.toNearestInt(), Justification::centred, 1, 0.8f);
        }
        if (! isEnabled()) g.endTransparencyLayer();
    }

    // =========================================================================
    // Tabs
    // =========================================================================
    Tabs::Tabs (juce::StringArray i, bool v, float fh) : items (std::move (i)), vertical (v), fontHeight (fh)
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    void Tabs::resized()
    {
        areas.clearQuick();
        const int n = items.size(), gap = 6;
        if (n == 0) return;
        if (vertical)
        {
            // the column filled, items no taller than they need
            const int h = juce::jmin (juce::roundToInt (fontHeight + 16.0f), (getHeight() - gap * (n - 1)) / n);
            const int total = h * n + gap * (n - 1);
            int y = (getHeight() - total) / 2;
            for (int i = 0; i < n; ++i) { areas.add ({ 0, y, getWidth(), h }); y += h + gap; }
            return;
        }
        // a row: as wide as the names, shrunk alike when there is not room; the spare shared out
        const auto f = barlow (fontHeight, true, 0.12f);
        juce::Array<float> widths;
        float total = 0.0f;
        for (auto& s : items)
        {
            widths.add (juce::GlyphArrangement::getStringWidth (f, s) + (hasDot != nullptr ? 34.0f : 24.0f));
            total += widths.getLast();
        }
        if (equalWidths)
            for (auto& w : widths) w = total / (float) n;
        const float room = (float) (getWidth() - gap * (n - 1));
        const float k = room / total;      // > 1: stretch to fill, < 1: squeeze
        float x = 0.0f;
        for (auto w : widths)
        {
            const float ww = w * k;
            areas.add (juce::Rectangle<float> (x, 0.0f, ww, (float) getHeight()).toNearestInt());
            x += ww + (float) gap;
        }
    }

    int Tabs::itemAt (juce::Point<int> p) const
    {
        for (int i = 0; i < areas.size(); ++i)
            if (areas[i].contains (p)) return i;
        return -1;
    }

    void Tabs::paint (Graphics& g)
    {
        if (! isEnabled()) g.beginTransparencyLayer (0.35f);
        g.setFont (barlow (fontHeight, true, 0.12f));
        for (int i = 0; i < items.size() && i < areas.size(); ++i)
        {
            auto area = areas[i].toFloat();
            const bool lit = isLit != nullptr && isLit (i);
            const bool over = i == hovered && isEnabled();
            if (lit)
            {
                g.setColour (tok::yellow);
                g.fillRoundedRectangle (area, 4.0f);
            }
            else if (! body.isTransparent())
            {
                // a grey button, lighter at the top, a little brighter under the mouse
                const auto c = over ? body.brighter (0.25f) : body;
                g.setGradientFill (juce::ColourGradient (c.brighter (0.12f), area.getX(), area.getY(),
                                                         c.darker (0.15f), area.getX(), area.getBottom(), false));
                g.fillRoundedRectangle (area, 4.0f);
                g.setColour (c.brighter (0.45f).withAlpha (0.5f));
                g.drawRoundedRectangle (area.reduced (0.5f), 4.0f, 1.0f);
            }
            else if (over)
            {
                g.setColour (tok::yellow.withAlpha (0.16f));
                g.fillRoundedRectangle (area, 4.0f);
            }
            if (! lit && items.size() == 1)
            {
                // a lone switch (SYNC): outlined, so it reads as a button when off
                g.setColour (tok::yellow.withAlpha (0.55f));
                g.drawRoundedRectangle (area.reduced (0.6f), 4.0f, 1.2f);
            }
            const auto ink = lit ? Colour (0xff111111) : (over ? tok::yellow.brighter (0.3f) : tok::yellow);
            g.setColour (ink);

            if (hasDot != nullptr)
            {
                // a lamp at the right: lit when this one is in use
                const auto lamp = Rect (7.0f, 7.0f).withCentre ({ area.getRight() - 12.0f, area.getCentreY() });
                if (onLamp != nullptr)
                {
                    // an LED in a dark bezel: red and glowing when on
                    const bool on = hasDot (i);
                    const auto led = lamp.expanded (1.0f);
                    if (on)
                    {
                        g.setColour (Colour (0xffff3a2a).withAlpha (0.35f));
                        g.fillEllipse (led.expanded (3.5f));
                    }
                    g.setColour (Colour (0xff0a0a0a));
                    g.fillEllipse (led.expanded (1.5f));
                    g.setGradientFill (juce::ColourGradient (on ? Colour (0xffffb0a0) : Colour (0xff6a2a24), led.getCentreX() - 1.5f, led.getCentreY() - 2.0f,
                                                             on ? Colour (0xffe0261a) : Colour (0xff2a0c0a), led.getCentreX(), led.getBottom(), true));
                    g.fillEllipse (led);
                    g.setColour (ink);
                }
                else if (hasDot (i)) g.fillEllipse (lamp);
                else                 g.drawEllipse (lamp.reduced (0.5f), 1.0f);
                area.removeFromRight (20.0f);
                if (vertical) area.removeFromLeft (10.0f);
            }
            g.drawText (items[i], area, vertical && hasDot != nullptr ? Justification::centredLeft : Justification::centred, false);
        }
        if (! isEnabled()) g.endTransparencyLayer();
    }

    void Tabs::mouseMove (const juce::MouseEvent& e)
    {
        const int i = itemAt (e.getPosition());
        if (i != hovered) { hovered = i; repaint(); }
    }

    void Tabs::mouseExit (const juce::MouseEvent&)
    {
        if (hovered != -1) { hovered = -1; repaint(); }
    }

    void Tabs::mouseDown (const juce::MouseEvent& e)
    {
        if (! isEnabled()) return;
        if (const int i = itemAt (e.getPosition()); i >= 0 && onLamp != nullptr && e.x >= areas[i].getRight() - 24)
        {
            onLamp (i);     // the LED: on or off, the page stays as it is
            repaint();
            return;
        }
        if (const int i = itemAt (e.getPosition()); i >= 0 && onClick != nullptr)
        {
            onClick (i);
            repaint();
        }
    }

    // =========================================================================
    // ValueBox
    // =========================================================================
    ValueBox::ValueBox()
    {
        setScrollWheelEnabled (false);
        setSliderStyle (juce::Slider::RotaryVerticalDrag);
        setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        setMouseDragSensitivity (400);
        setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    }

    void ValueBox::paint (Graphics& g)
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        if (! isEnabled()) g.beginTransparencyLayer (0.35f);
        g.setColour (juce::Colours::white.withAlpha (0.12f));
        g.drawRoundedRectangle (r.translated (0.0f, 1.0f), 4.0f, 1.0f);
        g.setColour (Colour (0xff050506));
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (isMouseOverOrDragging() && isEnabled() ? tok::yellow.withAlpha (0.55f) : Colour (0xff2c2d30));
        g.drawRoundedRectangle (r, 4.0f, 1.2f);
        g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.6f), 0.0f, r.getY(), juce::Colours::transparentBlack, 0.0f, r.getY() + 7.0f, false));
        g.fillRoundedRectangle (r.reduced (1.0f), 3.0f);
        if (editor == nullptr)
        {
            g.setColour (tok::yellow);
            g.setFont (mono (17.0f));
            g.drawText (getTextFromValue (getValue()), r, Justification::centred, false);
        }
        if (! isEnabled()) g.endTransparencyLayer();
    }

    void ValueBox::mouseDoubleClick (const juce::MouseEvent&)
    {
        if (choices.isEmpty()) openEditor();     // (with a list, a click opens it, and Type... is in it)
    }

    void ValueBox::openEditor()
    {
        if (! isEnabled() || editor != nullptr) return;
        editor = std::make_unique<juce::TextEditor>();
        editor->setFont (mono (17.0f));
        editor->setJustification (Justification::centred);
        editor->setColour (juce::TextEditor::backgroundColourId, Colour (0xff050506));
        editor->setColour (juce::TextEditor::textColourId, tok::yellow);
        editor->setColour (juce::TextEditor::highlightColourId, tok::yellow.withAlpha (0.3f));
        editor->setColour (juce::TextEditor::outlineColourId, tok::yellow.withAlpha (0.55f));
        editor->setColour (juce::TextEditor::focusedOutlineColourId, tok::yellow);
        editor->setColour (juce::CaretComponent::caretColourId, tok::yellow);
        editor->setText (getTextFromValue (getValue()).retainCharacters ("0123456789.-+"), false);
        editor->setBounds (getLocalBounds());
        editor->onReturnKey = [this] { closeEditor (true); };
        editor->onEscapeKey = [this] { closeEditor (false); };
        editor->onFocusLost = [this] { closeEditor (true); };
        addAndMakeVisible (*editor);
        editor->selectAll();
        editor->grabKeyboardFocus();
        repaint();
    }

    void ValueBox::mouseUp (const juce::MouseEvent& e)
    {
        juce::Slider::mouseUp (e);
        if (choices.isEmpty() || ! isEnabled() || editor != nullptr || ! e.mouseWasClicked()) return;

        // a click (not a drag): the list, and Type... for any other value
        juce::PopupMenu m;
        const int now = juce::roundToInt (getValue());
        for (int c : choices) m.addItem (c, juce::String (c), true, c == now);
        m.addSeparator();
        m.addItem (-1, "Type a number...");
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this),
                         [sp = juce::Component::SafePointer<ValueBox> (this)] (int r)
                         {
                             if (sp == nullptr || r == 0) return;
                             if (r == -1) { sp->openEditor(); return; }
                             sp->setValue (r, juce::sendNotificationSync);
                         });
    }

    void ValueBox::closeEditor (bool apply)
    {
        if (editor == nullptr) return;
        const auto text = editor->getText().trim();
        // let it go after this call returns: it is the one calling
        juce::MessageManager::callAsync ([old = std::shared_ptr<juce::TextEditor> (editor.release())] {});
        if (apply && text.containsAnyOf ("0123456789"))
            setValue (juce::jlimit (getMinimum(), getMaximum(), getValueFromText (text)), juce::sendNotificationSync);
        repaint();
    }

    // =========================================================================
    // Display
    // =========================================================================
    void Display::paint (Graphics& g)
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (juce::Colours::white.withAlpha (0.10f));
        g.drawRoundedRectangle (r.translated (0.0f, 1.0f), 4.0f, 1.0f);
        g.setColour (Colour (0xff030304));
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (Colour (0xff26272a));
        g.drawRoundedRectangle (r, 4.0f, 1.2f);
        g.setColour (tok::cream.withAlpha (0.9f));
        g.setFont (mono (17.0f));
        g.drawText (text, r, Justification::centred, false);
    }

    // =========================================================================
    // GlassButton
    // =========================================================================
    void GlassButton::paintButton (Graphics& g, bool over, bool down)
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        if (! isEnabled()) g.beginTransparencyLayer (0.35f);
        if (down)      { g.setColour (tok::yellow); g.fillRoundedRectangle (r, 4.0f); }
        else if (over) { g.setColour (tok::yellow.withAlpha (0.16f)); g.fillRoundedRectangle (r, 4.0f); }
        g.setColour (tok::yellow.withAlpha (down ? 1.0f : 0.55f));
        g.drawRoundedRectangle (r, 4.0f, 1.2f);
        g.setColour (down ? Colour (0xff111111) : (over ? tok::yellow.brighter (0.3f) : tok::yellow));
        g.setFont (barlow (14.0f, true, 0.14f));
        g.drawText (getButtonText().toUpperCase(), r, Justification::centred, false);
        if (! isEnabled()) g.endTransparencyLayer();
    }

    // =========================================================================
    // Readout
    // =========================================================================
    Readout::Readout()  { setMouseCursor (juce::MouseCursor::PointingHandCursor); }

    void Readout::setText (const juce::String& n, const juce::String& i, bool step)
    {
        if (n == name && i == info && step == canStep) return;
        name = n; info = i; canStep = step;
        repaint();
    }

    Rect Readout::arrowArea (int side) const
    {
        auto r = getLocalBounds().toFloat();
        return side < 0 ? r.removeFromLeft (30.0f) : r.removeFromRight (30.0f);
    }

    void Readout::paint (Graphics& g)
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (juce::Colours::white.withAlpha (0.12f));
        g.drawRoundedRectangle (r.translated (0.0f, 1.0f), 5.0f, 1.0f);
        g.setColour (Colour (0xff030304));
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (Colour (0xff2a2b2e));
        g.drawRoundedRectangle (r, 5.0f, 1.2f);
        g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.7f), 0.0f, r.getY(), juce::Colours::transparentBlack, 0.0f, r.getY() + 9.0f, false));
        g.fillRoundedRectangle (r.reduced (1.0f), 4.0f);

        if (canStep)
            for (int side : { -1, 1 })
            {
                g.setColour (hovered == side ? tok::yellow : Colour (0xfff2e9d0).withAlpha (0.8f));
                g.setFont (barlow (15.0f));
                g.drawText (side < 0 ? juce::String::fromUTF8 ("\xe2\x97\x80") : juce::String::fromUTF8 ("\xe2\x96\xb6"),
                            arrowArea (side), Justification::centred, false);
            }

        auto text = r.reduced (34.0f, 4.0f);
        g.setFont (mono (17.0f));
        g.setColour (Colour (0xfff2e9d0));
        g.drawFittedText (name.isNotEmpty() ? name : juce::String ("No patch"), text.removeFromTop (text.getHeight() * 0.56f).toNearestInt(),
                          Justification::centredBottom, 1, 0.8f);
        g.setFont (mono (12.0f));
        g.setColour (Colour (0xfff2e9d0).withAlpha (0.55f));
        g.drawFittedText (info, text.toNearestInt(), Justification::centredTop, 1, 0.7f);
    }

    void Readout::mouseDown (const juce::MouseEvent& e)
    {
        const auto p = e.position;
        if (canStep && arrowArea (-1).contains (p)) { if (onStep) onStep (-1); return; }
        if (canStep && arrowArea (1).contains (p))  { if (onStep) onStep (1); return; }
        if (onClick) onClick();
    }

    void Readout::mouseMove (const juce::MouseEvent& e)
    {
        const int h = canStep && arrowArea (-1).contains (e.position) ? -1 : canStep && arrowArea (1).contains (e.position) ? 1 : 0;
        if (h != hovered) { hovered = h; repaint(); }
    }

    void Readout::mouseExit (const juce::MouseEvent&)
    {
        if (hovered != 0) { hovered = 0; repaint(); }
    }
    int Tabs::naturalWidth() const
    {
        const auto f = barlow (fontHeight, true, 0.12f);
        float total = 0.0f;
        for (auto& s : items)
            total += juce::GlyphArrangement::getStringWidth (f, s) + (hasDot != nullptr ? 34.0f : 24.0f);
        return juce::roundToInt (total) + 6 * juce::jmax (0, items.size() - 1);
    }

    // =========================================================================
    // Selector
    // =========================================================================
    Selector::Selector (juce::StringArray i) : items (std::move (i))
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    Rect Selector::arrowArea (int side) const
    {
        auto r = getLocalBounds().toFloat();
        return side < 0 ? r.removeFromLeft (20.0f) : r.removeFromRight (20.0f);
    }

    void Selector::choose (int i)
    {
        if (items.isEmpty() || set == nullptr) return;
        i = (i % items.size() + items.size()) % items.size();
        set (i);
        refresh();
    }

    void Selector::paint (Graphics& g)
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (juce::Colours::white.withAlpha (0.12f));
        g.drawRoundedRectangle (r.translated (0.0f, 1.0f), 4.0f, 1.0f);
        g.setColour (Colour (0xff050506));
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (hovered == 2 ? tok::yellow.withAlpha (0.55f) : Colour (0xff2c2d30));
        g.drawRoundedRectangle (r, 4.0f, 1.2f);

        for (int side : { -1, 1 })
        {
            const auto a = arrowArea (side);
            g.setColour (hovered == side ? tok::yellow : tok::yellow.withAlpha (0.6f));
            juce::Path t;
            const auto c = a.getCentre();
            if (side < 0) t.addTriangle (c.x + 3.0f, c.y - 5.0f, c.x + 3.0f, c.y + 5.0f, c.x - 4.0f, c.y);
            else          t.addTriangle (c.x - 3.0f, c.y - 5.0f, c.x - 3.0f, c.y + 5.0f, c.x + 4.0f, c.y);
            g.fillPath (t);
        }
        g.setColour (tok::yellow);
        g.setFont (barlow (15.0f, true, 0.1f));
        g.drawFittedText (juce::isPositiveAndBelow (shown, items.size()) ? items[shown].toUpperCase() : juce::String(),
                          r.reduced (20.0f, 0.0f).toNearestInt(), Justification::centred, 1, 0.7f);
    }

    void Selector::mouseDown (const juce::MouseEvent& e)
    {
        if (arrowArea (-1).contains (e.position)) { choose (shown - 1); return; }
        if (arrowArea (1).contains (e.position))  { choose (shown + 1); return; }
        juce::PopupMenu menu;
        for (int i = 0; i < items.size(); ++i)
            menu.addItem (i + 1, items[i], true, i == shown);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMinimumWidth (getWidth()),
                            [safe = juce::Component::SafePointer<Selector> (this)] (int r)
                            {
                                if (safe != nullptr && r > 0) safe->choose (r - 1);
                            });
    }

    void Selector::mouseMove (const juce::MouseEvent& e)
    {
        const int h = arrowArea (-1).contains (e.position) ? -1 : arrowArea (1).contains (e.position) ? 1 : 2;
        if (h != hovered) { hovered = h; repaint(); }
    }

    void Selector::mouseExit (const juce::MouseEvent&)
    {
        if (hovered != 0) { hovered = 0; repaint(); }
    }

    // =========================================================================
    // StepLane
    // =========================================================================
    StepLane::StepLane()
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    void StepLane::refresh()
    {
        bool changed = false;
        for (int i = 0; i < columnCount; ++i)
        {
            const int v = getColumn != nullptr ? getColumn (i) : 0;
            if (v != shownColumns[(size_t) i]) { shownColumns[(size_t) i] = v; changed = true; }
        }
        const int lit = getSteps != nullptr ? (getSteps() & 0xffff) : 0xffff;
        const double at = getMarker != nullptr ? getMarker() : 0.0;
        if (lit != shownSteps || std::abs (at - marker) > 0.01 || changed) { shownSteps = lit; marker = at; repaint(); }
    }

    Rect StepLane::stepArea (int i) const
    {
        const auto w = columnWidth() * 0.5f;
        return Rect ((float) labelWidth + (float) i * w + 1.5f, (float) getHeight() - (float) ledHeight, w - 3.0f, (float) ledHeight);
    }

    void StepLane::paint (Graphics& g)
    {
        static const char* const names[levels] { "A", "E", "O", "U", "I" };
        const auto yellow = tok::yellow;
        const float laneBottom = laneHeight();

        // the vowels' names down the left
        g.setFont (barlow (9.5f, true, 0.06f));
        g.setColour (tok::silkDim);
        for (int v = 0; v < levels; ++v)
            g.drawText (names[v], Rect (0.0f, levelY (v) - 6.0f, (float) labelWidth - 3.0f, 12.0f), Justification::centredRight, false);

        // the column the marker is in, and the marker
        const auto lap = marker - 8.0 * std::floor (marker / 8.0);
        const int playing = juce::jlimit (0, columnCount - 1, (int) std::floor (lap));
        g.setColour (yellow.withAlpha (0.08f));
        g.fillRect (Rect ((float) labelWidth + (float) playing * columnWidth(), 0.0f, columnWidth(), laneBottom));

        // the lines, the path through the handles, the handles
        juce::Path path;
        for (int i = 0; i < columnCount; ++i)
        {
            const auto x = columnX (i);
            g.setColour (yellow.withAlpha (0.22f));
            g.fillRect (Rect (x - 0.5f, 2.0f, 1.0f, laneBottom - 4.0f));
            const juce::Point<float> handle (x, levelY (shownColumns[(size_t) i]));
            if (i == 0) path.startNewSubPath (handle); else path.lineTo (handle);
        }
        g.setColour (yellow.withAlpha (0.45f));
        g.strokePath (path, juce::PathStrokeType (1.2f));

        g.setFont (barlow (9.5f, true, 0.0f));
        for (int i = 0; i < columnCount; ++i)
        {
            const auto box = Rect (13.0f, 13.0f).withCentre ({ columnX (i), levelY (shownColumns[(size_t) i]) });
            g.setColour (i == playing ? yellow.brighter (0.35f) : yellow);
            g.fillEllipse (box);
            g.setColour (Colour (0xff111111));
            g.drawText (names[juce::jlimit (0, levels - 1, shownColumns[(size_t) i])], box, Justification::centred, false);
        }

        const auto mx = (float) labelWidth + (float) lap * columnWidth();
        g.setColour (juce::Colours::white.withAlpha (0.85f));
        g.fillRect (Rect (mx - 1.0f, 0.0f, 2.0f, laneBottom));

        // the gate's steps
        const int now = (int) std::floor (lap * 2.0) % stepCount;
        for (int i = 0; i < stepCount; ++i)
        {
            const auto led = stepArea (i);
            const bool on = (shownSteps >> i & 1) != 0;
            g.setColour (on ? (i == now ? yellow.brighter (0.45f) : yellow) : Colour (0xff1a1c1f));
            g.fillRoundedRectangle (led, 2.0f);
            g.setColour (i == now ? juce::Colours::white.withAlpha (0.9f) : yellow.withAlpha (on ? 0.0f : 0.45f));
            g.drawRoundedRectangle (led.reduced (0.5f), 2.0f, 1.0f);
        }
    }

    void StepLane::mouseDown (const juce::MouseEvent& e)
    {
        if ((float) e.y > laneHeight())
        {
            for (int i = 0; i < stepCount; ++i)
                if (stepArea (i).expanded (1.5f, 3.0f).contains (e.position) && getSteps != nullptr && setSteps != nullptr)
                {
                    setSteps (getSteps() ^ (1 << i));
                    refresh();
                }
            return;
        }
        drawing = true;
        setColumnAt (e.position);
    }

    void StepLane::mouseDrag (const juce::MouseEvent& e)
    {
        if (drawing) setColumnAt (e.position);
    }

    void StepLane::setColumnAt (juce::Point<float> p)
    {
        const int i = (int) std::floor ((p.x - (float) labelWidth) / columnWidth());
        if (i < 0 || i >= columnCount || setColumn == nullptr) return;
        const auto spacing = (laneHeight() - 16.0f) / (float) (levels - 1);
        const int v = juce::jlimit (0, levels - 1, juce::roundToInt ((p.y - 8.0f) / spacing));
        if (v != shownColumns[(size_t) i]) { setColumn (i, v); refresh(); }
    }

    // =========================================================================
    // MatrixPanel
    // =========================================================================
    MatrixPanel::MatrixPanel (juce::StringArray s, juce::StringArray d) : sources (std::move (s)), destinations (std::move (d))
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    Rect MatrixPanel::rowArea (int i) const
    {
        return { (float) listLeft, (float) (i * (rowHeight + rowGap)), (float) (getWidth() - listLeft), (float) rowHeight };
    }

    void MatrixPanel::refresh()
    {
        const int now = getRoutes != nullptr ? getRoutes (source) : 0;
        if (now != shown) { shown = now; repaint(); }
    }

    void MatrixPanel::paint (Graphics& g)
    {
        const auto yellow = tok::yellow;
        g.setFont (barlow (13.0f, true, 0.12f));
        for (int i = 0; i < sources.size(); ++i)
        {
            const auto area = sourceArea (i).toFloat();
            if (i == source) { g.setColour (yellow); g.fillRoundedRectangle (area, 4.0f); g.setColour (Colour (0xff111111)); }
            else             { g.setColour (yellow); }
            g.drawText (sources[i], area, Justification::centred, false);
        }
        g.setColour (yellow.withAlpha (0.25f));
        g.fillRect (Rect ((float) listLeft - 9.0f, 0.0f, 1.0f, (float) getHeight()));

        g.setFont (barlow (12.0f, true, 0.12f));
        for (int i = 0; i < destinations.size(); ++i)
        {
            const auto area = rowArea (i);
            const bool on = (shown >> i & 1) != 0;
            if (on)            { g.setColour (yellow); g.fillRoundedRectangle (area, 4.0f); }
            else if (i == over) { g.setColour (yellow.withAlpha (0.16f)); g.fillRoundedRectangle (area, 4.0f); }
            g.setColour (on ? Colour (0xff111111) : yellow);
            g.drawText (destinations[i], area, Justification::centred, false);
        }
    }

    void MatrixPanel::mouseDown (const juce::MouseEvent& e)
    {
        for (int i = 0; i < sources.size(); ++i)
            if (sourceArea (i).contains (e.getPosition()) && i != source) { source = i; shown = -1; refresh(); repaint(); return; }
        for (int i = 0; i < destinations.size(); ++i)
            if (rowArea (i).contains (e.position) && getRoutes != nullptr && setRoutes != nullptr)
            {
                setRoutes (source, getRoutes (source) ^ (1 << i));
                refresh();
                return;
            }
    }

    void MatrixPanel::mouseMove (const juce::MouseEvent& e)
    {
        int now = -1;
        for (int i = 0; i < destinations.size(); ++i)
            if (rowArea (i).contains (e.position)) now = i;
        if (now != over) { over = now; repaint(); }
    }

    void MatrixPanel::mouseExit (const juce::MouseEvent&)
    {
        if (over != -1) { over = -1; repaint(); }
    }
}
