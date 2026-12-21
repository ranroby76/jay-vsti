// Jay - look and feel (Colosseum colours; SFZ Player vertical sliders)
#pragma once

#include <JuceHeader.h>

namespace jay
{
    namespace colours
    {
        const juce::Colour background   { 0xff1e1e1e };
        const juce::Colour header       { 0xff1a1a1a };
        const juce::Colour panel        { 0xff262626 };
        const juce::Colour panelEdge    { 0xff3a3a3a };
        const juce::Colour row          { 0xff2d2d2d };
        const juce::Colour green        { 0xff2E7D32 };
        const juce::Colour greenBright  { 0xff4CAF50 };
        const juce::Colour gold         { 0xffD4A843 };
        const juce::Colour cyan         { 0xff00BCD4 };
        const juce::Colour red          { 0xffB03030 };
        const juce::Colour text         { 0xffE0E0E0 };
        const juce::Colour textDim      { 0xff9A9A9A };
    }

    class JayLookAndFeel final : public juce::LookAndFeel_V4
    {
    public:
        JayLookAndFeel()
        {
            using namespace colours;
            setColourScheme ({ background, panel, panel, panelEdge, text, cyan, juce::Colours::white, row, text });
            setColour (juce::TextButton::buttonColourId, juce::Colour (0xff3a3a3a));
            setColour (juce::TextButton::textColourOffId, text);
            setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff1A1A22));
            setColour (juce::ComboBox::outlineColourId, panelEdge);
            setColour (juce::ComboBox::arrowColourId, gold);
            setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff15151a));
            setColour (juce::TextEditor::outlineColourId, panelEdge);
            setColour (juce::Slider::trackColourId, juce::Colour (0xff50648c));
            setColour (juce::Slider::thumbColourId, juce::Colour (0xffc8c8d8));
            setColour (juce::Slider::backgroundColourId, juce::Colour (0xff15151a));
            setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            setColour (juce::GroupComponent::outlineColourId, panelEdge);
            setColour (juce::ToggleButton::tickColourId, greenBright);
            setColour (juce::ProgressBar::foregroundColourId, greenBright);
            setColour (juce::ProgressBar::backgroundColourId, juce::Colour (0xff15151a));
            setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff222228));
        }

        // SFZ Player style vertical slider: track, fill and a value thumb
        void drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
                               float sliderPos, float minPos, float maxPos,
                               juce::Slider::SliderStyle style, juce::Slider& slider) override
        {
            if (style != juce::Slider::LinearVertical)
            {
                LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, sliderPos, minPos, maxPos, style, slider);
                return;
            }
            const float trackW = 6.0f, cx = (float) x + (float) width * 0.5f;
            g.setColour (juce::Colour (30, 30, 40));
            g.fillRoundedRectangle (cx - trackW * 0.5f, (float) y, trackW, (float) height, 3.0f);
            const float fillH = (float) (y + height) - sliderPos;
            if (fillH > 0)
            {
                g.setColour (juce::Colour (80, 100, 160));
                g.fillRoundedRectangle (cx - trackW * 0.5f, sliderPos, trackW, fillH, 3.0f);
            }
            const float thumbW = juce::jmin (36.0f, (float) width), thumbH = 20.0f;
            auto tb = juce::Rectangle<float> (cx - thumbW * 0.5f, sliderPos - thumbH * 0.5f, thumbW, thumbH);
            g.setColour (juce::Colour (90, 100, 130));
            g.fillRoundedRectangle (tb, 4.0f);
            g.setColour (juce::Colour (140, 150, 180));
            g.drawRoundedRectangle (tb, 4.0f, 1.0f);
            g.setColour (juce::Colours::white);
            g.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
            g.drawFittedText (slider.getTextFromValue (slider.getValue()), tb.toNearestInt(), juce::Justification::centred, 1, 0.7f);
        }

        int getSliderThumbRadius (juce::Slider& s) override
        {
            return s.getSliderStyle() == juce::Slider::LinearVertical ? 10 : LookAndFeel_V4::getSliderThumbRadius (s);
        }
    };
}
