// Jay - the sampling keyboard (after Sampler Arena): choose the keys to sample,
// see and drag the zones they will cover, and give single keys their own
// settings with their small "E" button.
#pragma once

#include <JuceHeader.h>
#include "CaptureEngine.h"
#include "JayLookAndFeel.h"
#include "Registration.h"

namespace jay
{
    class SamplingKeyboard final : public juce::Component
    {
    public:
        SamplingKeyboard (CaptureSettings&, juce::MidiKeyboardState& audition);

        std::function<void()> onChange;                           // keys, zones or a key's settings changed
        std::function<void (int note, juce::Rectangle<int>)> onEditKey;   // the "E" of a key (local area)
        std::function<void()> onDemoLimit;                        // the demo: a key past the 8th was refused

        void paint (juce::Graphics&) override;
        void mouseMove (const juce::MouseEvent&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;

        int  xOfNote (int note) const;                            // key centre
        static constexpr int graphH = 146, keysH = 150;
        static constexpr float whiteW = 22.0f;

    private:
        CaptureSettings& settings;
        juce::MidiKeyboardState& audition;

        enum class Drag { none, select, deselect, boundary, audition };
        Drag drag = Drag::none;
        int dragBoundary = 0;      // boundaries key: 0 first, -1 last, n zone n
        int lastNote = -1;
        int auditionNote = -1;
        juce::uint32 lastAuditionMs = 0;

        static bool isBlack (int n) { const int k = n % 12; return k == 1 || k == 3 || k == 6 || k == 8 || k == 10; }
        static int  whiteIndex (int n);
        juce::Rectangle<float> keyRect (int note) const;
        juce::Rectangle<float> editRect (int note) const;
        int  noteAtKeys (juce::Point<float>) const;                // -1 when none
        int  nearestNote (float x) const;
        int  boundaryAt (juce::Point<float>, const std::vector<KeyZone>&) const;   // INT_MIN when none
        float leftEdge (int note) const;
        float rightEdge (int note) const;
        void setKey (int note, bool on);
        void startAudition (int note, float y);
        void stopAudition();
        void changed();
    };

    // Velocity layer rows (lowest / highest velocity, X) with "+ Layer" and "Even split".
    // Used by a key's E panel and by the global Edit panel on the Settings tab.
    class VelocityLayersEditor final : public juce::Component
    {
    public:
        using Getter = std::function<std::vector<VelRange>()>;
        using Setter = std::function<void (std::vector<VelRange>)>;
        VelocityLayersEditor (Getter, Setter, std::function<void()> onHeightChange);

        void rebuild();                 // after the layers were changed from outside
        int  idealHeight() const;
        void resized() override;

    private:
        struct LayerRow
        {
            juce::Label label;
            juce::Slider lo, hi;
            juce::TextButton remove { "X" };
        };

        Getter get;
        Setter set;
        std::function<void()> onHeightChange;
        juce::OwnedArray<LayerRow> rows;
        juce::TextButton addLayer { "+ Layer" }, evenSplit { "Even split" };
        juce::Label headLo, headHi;
    };

    // The panel the "E" button opens (inside a CallOutBox)
    class KeyEditPanel final : public juce::Component
    {
    public:
        KeyEditPanel (CaptureSettings&, int note, std::function<void()> onChange);
        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        CaptureSettings& settings;
        const int note;
        std::function<void()> onChange;

        juce::ToggleButton velToggle { "Own velocity layers" }, durToggle { "Own note length" },
                           shiftToggle { "Key shift" };
        VelocityLayersEditor velEditor;
        juce::Label velInfo;
        juce::TextButton durMode;
        juce::Slider durSlider, shiftSlider;
        juce::Label shiftInfo, nameLabel;
        juce::TextEditor nameEdit;
        juce::TextButton resetBtn { "Reset this key" };

        KeyOverride& ov();
        void refresh();
        void layoutAndSize();
        void changed();
    };

    // The panel the Settings tab's "Edit" button opens: the velocity layers of every key
    // that has no velocity layers of its own (E)
    class GlobalVelocityPanel final : public juce::Component
    {
    public:
        GlobalVelocityPanel (CaptureSettings&, std::function<void()> onChange);
        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        CaptureSettings& settings;
        std::function<void()> onChange;
        VelocityLayersEditor editor;
        juce::Label info;
        void layoutAndSize();
    };
}
