// Jay - the Play tab's hardware look, after Fanan's Cayman synthesiser panel (ConsolePanels.cpp):
// an enamel plate (red here, where Cayman's is blue-grey) with a fine grain and printed sections,
// machined knobs on coloured marker discs, and black glass islands with yellow tabs and values.
// All drawn in code. Fonts: Barlow Condensed and Share Tech Mono (SIL OFL, assets/fonts).
#pragma once

#include <JuceHeader.h>
#include <array>
#include <functional>

namespace jay::cay
{
    namespace tok
    {
        const juce::Colour rack      { 0xff141517 };     // round the plate
        const juce::Colour enamelTop { 0xff992f27 };     // the plate: oxblood enamel, lit from above
        const juce::Colour enamelMid { 0xff84261f };
        const juce::Colour enamelBot { 0xff661c17 };
        const juce::Colour silk      { 0xfff1eee6 };     // the printing
        const juce::Colour silkDim   = silk.withAlpha (0.72f);
        const juce::Colour silkLine  = silk.withAlpha (0.55f);
        const juce::Colour yellow    { 0xfff2c230 };     // tabs and values on the glass
        const juce::Colour cream     { 0xfff2e9d0 };     // the readouts' letters
        const juce::Colour glassTop  { 0xff0a0a0b };
        const juce::Colour glassBot  { 0xff141517 };

        // the knobs' marker discs
        const juce::Colour markSlate { 0xff2b3138 };     // the section's main controls
        const juce::Colour markAmber { 0xffc08a2c };     // levels and amounts
        const juce::Colour markSteel { 0xff5d6670 };     // times and rates
    }

    juce::Font barlow (float height, bool bold = true, float kerning = 0.0f);
    juce::Font mono (float height);

    // ---- Drawing --------------------------------------------------------------------------
    juce::Colour plateColourAt (float y, float height);
    void drawPlate (juce::Graphics&, juce::Rectangle<float> plate);                  // enamel, grain, edges, screws
    void drawSection (juce::Graphics&, juce::Rectangle<float> r, const juce::String& title, float plateHeight);
    void drawGlass (juce::Graphics&, const juce::Path& glass);                       // a black island set into the plate
    void silkText (juce::Graphics&, const juce::String&, juce::Rectangle<float>, float size, juce::Colour,
                   float kerning, juce::Justification = juce::Justification::centred, bool bold = true);
    void glassText (juce::Graphics&, const juce::String&, juce::Rectangle<float>, float size = 12.0f,
                    juce::Justification = juce::Justification::centred);              // dim yellow on the glass

    // ---- A knob ---------------------------------------------------------------------------
    // Its centre sits `centreY` from the top of its bounds, its caption `captionDrop` under the
    // centre (the same for the plate's two sizes, so a row of captions lines up). Hovered or
    // turned, the caption shows the value. While the matrix moves it, the pointer shows where it
    // is now and a white notch where it is set.
    enum class Mark { slate, amber, steel };
    enum class Size { small, large, mini };

    class Knob final : public juce::Slider
    {
    public:
        struct Metrics { float skirt, disc; int centreY, captionDrop, height; };
        static Metrics metrics (Size);

        Knob();
        // The disc's colour, its size, the printed scale (spread over the sweep; empty strings
        // skip a place) and, for a stepped knob, one tick per step.
        void setLook (Mark, Size, juce::StringArray scale, int steps = 0);
        void setCaption (const juce::String& c)   { caption = c; repaint(); }
        void setNamesValue (bool b)               { namesValue = b; repaint(); }   // the caption is the value's name (a wave, a note)
        Size getSize() const                      { return size; }

        std::function<float()> modulation;        // how far the matrix moves it now, in its travel
        void refreshModulation();                 // repaints when that has changed

        void paint (juce::Graphics&) override;
        void resized() override                   { base = {}; }
        bool hitTest (int x, int y) override;
        void mouseEnter (const juce::MouseEvent& e) override { juce::Slider::mouseEnter (e); repaint(); }
        void mouseExit (const juce::MouseEvent& e) override  { juce::Slider::mouseExit (e); repaint(); }

    private:
        Mark mark = Mark::slate;
        Size size = Size::small;
        juce::StringArray scale;
        int steps = 0;
        bool namesValue = false;
        float shownMod = 0.0f;
        juce::String caption;
        juce::Image base;              // everything but the pointer, at the screen's pixel scale
        float baseScale = 0.0f;

        juce::Point<float> centre() const  { return { (float) getWidth() * 0.5f, (float) metrics (size).centreY }; }
        float skirtRadius() const          { return metrics (size).skirt; }
        float discRadius() const           { return metrics (size).disc; }
        juce::Image render (float pixelScale) const;
    };

    // ---- Yellow tabs on the glass -----------------------------------------------------------
    // A row (or a column) of buttons: lit ones yellow with black letters, the others yellow letters.
    class Tabs final : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit Tabs (juce::StringArray items, bool vertical = false, float fontHeight = 13.0f);

        std::function<bool (int)> isLit;        // what is on now
        std::function<bool (int)> hasDot;       // a small lamp beside the name (this one is in use)
        std::function<void (int)> onClick;
        std::function<void (int)> onLamp;       // set: the lamp is an LED switch of its own (an effect on or off)
        juce::Colour body;                      // set: the tabs not chosen are buttons of this colour
        bool equalWidths = false;               // a row of tabs all the same width

        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseMove (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void enablementChanged() override        { repaint(); }
        int naturalWidth() const;                 // a row's width with every name at its own width
        int itemAt (juce::Point<int>) const;      // the tab under a point, or -1

    private:
        juce::StringArray items;
        juce::Array<juce::Rectangle<int>> areas;
        bool vertical;
        float fontHeight;
        int hovered = -1;
    };

    // ---- A value in a square on the glass: drag up and down, the wheel, or double-click to type --
    class ValueBox final : public juce::Slider
    {
    public:
        ValueBox();
        void paint (juce::Graphics&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;
        void mouseEnter (const juce::MouseEvent& e) override { juce::Slider::mouseEnter (e); repaint(); }
        void mouseUp (const juce::MouseEvent&) override;
        juce::Array<int> choices;               // set: a click opens a list of these values (and Type...)
        void mouseExit (const juce::MouseEvent& e) override  { juce::Slider::mouseExit (e); repaint(); }

    private:
        std::unique_ptr<juce::TextEditor> editor;
        void closeEditor (bool apply);
        void openEditor();
    };

    // ---- A read-only window on the glass ------------------------------------------------------
    class Display final : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        Display() = default;
        void setText (const juce::String& t)    { if (t != text) { text = t; repaint(); } }
        void paint (juce::Graphics&) override;

    private:
        juce::String text;
    };

    // ---- An action button on the glass: yellow letters in a thin yellow frame ----------------
    class GlassButton final : public juce::Button
    {
    public:
        explicit GlassButton (const juce::String& name) : juce::Button (name) {}
        void paintButton (juce::Graphics&, bool over, bool down) override;
    };

    // ---- The patch readout: a dark window in the glass ---------------------------------------
    class Readout final : public juce::Component
    {
    public:
        Readout();
        void setText (const juce::String& name, const juce::String& info, bool canStep);

        std::function<void (int)> onStep;      // -1 / +1: the file's previous / next preset
        std::function<void()> onClick;         // the name: a menu of the file's presets

        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseMove (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;

    private:
        juce::String name, info;
        bool canStep = false;
        int hovered = 0;     // -1 left arrow, 1 right arrow, 0 none
        juce::Rectangle<float> arrowArea (int side) const;
    };
    // ---- A choice in a window on the glass: arrows either side, a click for the whole list ----
    class Selector final : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit Selector (juce::StringArray items);

        std::function<int()> get;
        std::function<void (int)> set;
        void refresh()                            { if (get != nullptr && get() != shown) { shown = get(); repaint(); } }

        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseMove (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;

    private:
        juce::StringArray items;
        int shown = -1, hovered = 0;
        juce::Rectangle<float> arrowArea (int side) const;
        void choose (int i);
    };

    // ---- The vowel's lane: eight columns, a vowel each, the marker stepping across them; under
    //      them the gate's 16 steps, two a column (Cayman's StepLane) ------------------------------
    class StepLane final : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        StepLane();

        std::function<int (int)> getColumn;           // 0..4: A E O U I
        std::function<void (int, int)> setColumn;
        std::function<int()> getSteps;                // a bit a step, lit = open
        std::function<void (int)> setSteps;
        std::function<double()> getMarker;            // 0..8
        void refresh();

        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override   { drawing = false; }

    private:
        static constexpr int columnCount = 8, stepCount = 16, labelWidth = 14, ledHeight = 10, levels = 5;
        std::array<int, columnCount> shownColumns { -1, -1, -1, -1, -1, -1, -1, -1 };
        int shownSteps = -1;
        double marker = 0.0;
        bool drawing = false;

        float laneHeight() const      { return (float) getHeight() - (float) ledHeight - 7.0f; }
        float columnWidth() const     { return ((float) getWidth() - (float) labelWidth) / (float) columnCount; }
        float columnX (int i) const   { return (float) labelWidth + ((float) i + 0.5f) * columnWidth(); }
        float levelY (int v) const    { return 8.0f + (float) juce::jlimit (0, levels - 1, v) * (laneHeight() - 16.0f) / (float) (levels - 1); }
        juce::Rectangle<float> stepArea (int i) const;
        void setColumnAt (juce::Point<float>);
    };

    // ---- The matrix: the LFOs as buttons down its left, and down its right every knob they can
    //      play, each lit while the chosen LFO plays it (Cayman's MatrixPanel) ----------------------
    class MatrixPanel final : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        MatrixPanel (juce::StringArray sources, juce::StringArray destinations);

        std::function<int (int)> getRoutes;           // a bit for each destination
        std::function<void (int, int)> setRoutes;
        void refresh();

        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseMove (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;

    private:
        static constexpr int listLeft = 84, rowHeight = 18, rowGap = 3;
        juce::StringArray sources, destinations;
        int source = 0, shown = -1, over = -1;
        juce::Rectangle<int> sourceArea (int i) const   { return { 0, i * 34, listLeft - 18, 28 }; }
        juce::Rectangle<float> rowArea (int i) const;
    };
}
