// Jay - the keyboard along the bottom: the colours flipped (long keys black, short keys ivory, as on
// some vintage synths) and drawn with depth - each key has a lit top, a front face that gets thinner
// when it is pressed, and the short keys cast a shadow on the long ones.
#pragma once

#include <JuceHeader.h>
#include "JayLookAndFeel.h"

namespace jay
{
    class Keyboard3D final : public juce::MidiKeyboardComponent
    {
    public:
        Keyboard3D (juce::MidiKeyboardState& s, Orientation o) : juce::MidiKeyboardComponent (s, o)
        {
            setColour (textLabelColourId, juce::Colour (0xff8a8a8a));
            setColour (whiteNoteColourId, juce::Colour (0xff050505));    // the gaps between the keys
            setColour (shadowColourId, juce::Colours::black.withAlpha (0.6f));
            setBlackNoteLengthProportion (0.62f);
        }

    protected:
        // the long keys: black, glossy
        void drawWhiteNote (int note, juce::Graphics& g, juce::Rectangle<float> area,
                            bool isDown, bool isOver, juce::Colour, juce::Colour textColour) override
        {
            auto key = area.reduced (0.6f, 0.0f).withTrimmedBottom (1.0f);
            const float front = isDown ? 2.0f : juce::jmax (4.0f, key.getHeight() * 0.075f);   // the key's front face
            auto top = key.withTrimmedBottom (front);
            const auto lip = key.withTop (top.getBottom());
            const auto glow = colours::greenBright;

            // the top: lit from above, darker towards the player when pressed (it tips down)
            juce::ColourGradient body (juce::Colour (isDown ? 0xff141414 : 0xff1e1e1e), 0.0f, top.getY(),
                                       juce::Colour (isDown ? 0xff262626 : 0xff333333), 0.0f, top.getBottom(), false);
            body.addColour (0.82, juce::Colour (isDown ? 0xff202020 : 0xff2a2a2a));
            g.setGradientFill (body);
            g.fillRoundedRectangle (top, 1.5f);
            if (isOver && ! isDown) { g.setColour (juce::Colours::white.withAlpha (0.05f)); g.fillRoundedRectangle (top, 1.5f); }
            if (isDown) { g.setColour (glow.withAlpha (0.28f)); g.fillRoundedRectangle (top, 1.5f); }

            // a soft gloss along the upper part, and the edges catching the light
            g.setGradientFill ({ juce::Colours::white.withAlpha (isDown ? 0.03f : 0.07f), 0.0f, top.getY() + top.getHeight() * 0.45f,
                                 juce::Colours::transparentWhite, 0.0f, top.getY() + top.getHeight() * 0.95f, false });
            g.fillRect (top.withTrimmedTop (top.getHeight() * 0.45f).reduced (1.5f, 0.0f));
            g.setColour (juce::Colours::white.withAlpha (0.10f));
            g.fillRect (top.withWidth (1.0f));
            g.setColour (juce::Colours::black.withAlpha (0.8f));
            g.fillRect (top.withLeft (top.getRight() - 1.0f));

            // the front face, a step down: its edge catches the light
            g.setGradientFill ({ juce::Colour (0xff4c4c4c), 0.0f, lip.getY(), juce::Colour (0xff080808), 0.0f, lip.getBottom(), false });
            g.fillRect (lip);
            g.setColour (juce::Colours::white.withAlpha (isDown ? 0.08f : 0.22f));
            g.fillRect (lip.withHeight (1.0f));
            g.setColour (juce::Colours::black.withAlpha (0.6f));
            g.fillRect (top.withHeight (top.getHeight() * 0.04f + 1.0f));   // in the shade at the back
            if (isDown) { g.setColour (glow.withAlpha (0.35f)); g.fillRect (lip); }

            if (const auto text = getWhiteNoteText (note); text.isNotEmpty())
            {
                g.setColour (isDown ? juce::Colours::white : textColour);
                g.setFont (juce::Font (juce::FontOptions (juce::jmin (11.0f, getKeyWidth() * 0.85f))).withHorizontalScale (0.85f));
                g.drawText (text, top.withTrimmedBottom (2.0f), juce::Justification::centredBottom, false);
            }
        }

        // the short keys: ivory, raised, with a shadow on the keys under them
        void drawBlackNote (int, juce::Graphics& g, juce::Rectangle<float> area, bool isDown, bool isOver, juce::Colour) override
        {
            auto key = area.reduced (area.getWidth() * 0.06f, 0.0f);

            // the shadow it throws to the right and towards the player
            if (! isDown)
            {
                g.setColour (juce::Colours::black.withAlpha (0.35f));
                g.fillRoundedRectangle (key.translated (3.5f, 4.0f).expanded (1.0f), 3.0f);
                g.setColour (juce::Colours::black.withAlpha (0.55f));
                g.fillRoundedRectangle (key.translated (2.0f, 2.5f), 2.0f);
            }

            const float front = isDown ? 2.0f : juce::jmax (4.0f, key.getHeight() * 0.13f);
            auto top = key.withTrimmedBottom (front);
            const auto lip = key.withTop (top.getBottom());
            const auto glow = colours::greenBright;

            // the sides of the key, then the top inset from them (a raised cap)
            g.setColour (juce::Colour (isDown ? 0xffa8a397 : 0xffb9b4a8));
            g.fillRoundedRectangle (key.withTrimmedTop (-1.0f), 2.0f);
            auto cap = top.reduced (1.2f, 0.0f).withTrimmedBottom (1.0f);
            juce::ColourGradient body (juce::Colour (isDown ? 0xffd8d3c6 : 0xfffbf8ef), 0.0f, cap.getY(),
                                       juce::Colour (isDown ? 0xffc6c0b2 : 0xffe4dfd3), 0.0f, cap.getBottom(), false);
            g.setGradientFill (body);
            g.fillRoundedRectangle (cap, 1.5f);
            if (isOver && ! isDown) { g.setColour (juce::Colours::white.withAlpha (0.25f)); g.fillRoundedRectangle (cap, 1.5f); }
            if (isDown) { g.setColour (glow.withAlpha (0.45f)); g.fillRoundedRectangle (cap, 1.5f); }

            // a highlight down the left of the cap
            g.setColour (juce::Colours::white.withAlpha (0.7f));
            g.fillRect (cap.withWidth (1.0f).reduced (0.0f, 2.0f));

            // the front face: darker ivory, rounded at the bottom
            g.setGradientFill ({ juce::Colour (0xffcbc5b8), 0.0f, lip.getY(), juce::Colour (0xff8f897d), 0.0f, lip.getBottom(), false });
            g.fillRoundedRectangle (lip.withTrimmedTop (-1.0f), 2.0f);
            if (isDown) { g.setColour (glow.withAlpha (0.4f)); g.fillRoundedRectangle (lip.withTrimmedTop (-1.0f), 2.0f); }
        }
    };
}
