// Jay - Play tab: the SFZ Player's controls for the captured instrument, as a hardware panel in the
// Cayman style: a red enamel plate with printed sections of knobs, and black glass round it on three
// sides - a band across the top for the patch, a column down the right (the voice, loop sync and
// the matrix, on tabs), and a band along the bottom with Cayman's effects on pages, each with its
// LED switch - and a niche set into the plate for the filter type.
#pragma once

#include <JuceHeader.h>
#include "JayLookAndFeel.h"
#include "CaymanLook.h"
#include "SamplerEngine.h"
#include "MidiLinkUi.h"
#include <map>

class JayProcessor;

namespace jay
{
    class PlayTab final : public juce::Component, private juce::Timer
    {
    public:
        explicit PlayTab (JayProcessor&);
        ~PlayTab() override;

        void paint (juce::Graphics&) override;
        void resized() override;

        void refreshFromProcessor();   // instrument / preset list changed
        void showPages (int column, int effects);   // the column's and the effects band's pages (for the tests' pictures)

    private:
        // A control on a sampler parameter: a knob or a value on the glass. It moves 0..100 mapped
        // onto the parameter's range (log or linear), or the range itself (direct).
        struct Control
        {
            std::unique_ptr<juce::Slider> slider;
            std::function<float()> get;
            std::function<void (float)> set;
            std::function<juce::String (float)> format;
            float mn = 0, mx = 1;
            bool log = false, direct = false;
            void* paramPtr = nullptr;            // the parameter it moves (MIDI LINK finds its name by it)

            float toParam (double v) const;
            double fromParam (float p) const;
        };

        // Where something shows: always (group 0), on a page of the column (1) or of the effects band (2),
        // and only while `when` says so
        struct Placement { juce::Component* c; int group, page; std::function<bool()> when; };
        struct Section { juce::Rectangle<int> r; juce::String title; };
        struct Caption { juce::Rectangle<int> r; juce::String text; int group, page; };

        JayProcessor& proc;
        juce::OwnedArray<Control> controls;
        std::map<juce::String, Control*> byId;
        std::unique_ptr<juce::FileChooser> chooser;
        juce::File lastFolder;

        // the top band
        cay::GlassButton loadPatchBtn { "Load Patch" }, savePatchBtn { "Save" },
                         savePatchAsBtn { "Save As" }, exportSfzBtn { "Export SFZ" };
        cay::Readout readout;
        jay::ui::LinkCanvas linkCanvas;          // MIDI LINK: the last controller moved, to drag onto a control

        // the niche
        cay::Selector filterType;

        // the column
        cay::Tabs columnTabs { { "VOICE", "SYNC", "MATRIX" } },
                  voiceTabs { { "POLY", "MONO" } },
                  monoTabs { { "HOLD STOLEN", "RETRIG NEW", "RETRIG STOLEN" }, true, 12.0f },
                  syncTabs { { "LOOP SYNC", "HOST TEMPO" } };
        cay::Display voicesDisplay, layerDisplay;
        cay::MatrixPanel matrix;

        // the effects band
        cay::Tabs fxTabs { { "LFO 1", "LFO 2", "VIBRATION", "CHORUS", "PHASER", "WAH", "VOWEL", "DELAY", "REVERB" }, false, 12.5f };
        cay::StepLane vowelLane;
        cay::Tabs vowelMode { { "MORPH", "JUMP" }, true, 12.0f };
        cay::Tabs vowelDir { { "UP", "UP-DOWN" }, true, 12.0f };
        cay::Tabs chorusMode { { "CLASSIC", "SUPER" }, true, 12.0f };
        cay::Tabs reverbAlgo { { "HALL", "PLATE" }, true, 12.0f };
        juce::OwnedArray<cay::Tabs> toggles;     // the SYNC buttons
        std::vector<void*> toggleParams;         // ... and what each switches

        int columnPage = 0, fxPage = 0;
        juce::int64 shownState = -1;             // the tabs' state as last painted
        int tick = 0;
        std::vector<Placement> placements;

        // what the backdrop draws: the plate's sections, the glass, the captions on the glass
        std::unique_ptr<juce::Component> backdrop;
        std::vector<Section> sections;
        juce::Path glass;
        std::vector<juce::Rectangle<float>> niches;
        std::vector<Caption> glassCaptions;
        struct Rule { juce::Line<float> line; int group, page; };
        std::vector<Rule> glassRules;
        void paintBackdrop (juce::Graphics&);

        Control& add (const juce::String& id, const juce::String& caption, std::atomic<float>& param,
                      float mn, float mx, bool log, std::function<juce::String (float)> fmt, cay::Size = cay::Size::small);
        Control& addDestination (const juce::String& id, const juce::String& caption, std::atomic<float>& param,
                                 SamplerEngine::Destination, std::function<juce::String (float)> fmt, cay::Size = cay::Size::small);
        Control& addChoice (const juce::String& id, const juce::String& caption, std::atomic<int>& param,
                            const char* const* names, int count);
        Control& addBox (const juce::String& id, std::atomic<float>& param, float mn, float mx, double step,
                         std::function<juce::String (float)> fmt);
        Control& addIntBox (const juce::String& id, std::atomic<int>& param, int mn, int mx);
        cay::Tabs& addToggle (const juce::String& text, std::atomic<bool>& param);
        void look (const char* id, cay::Mark, juce::StringArray scale, cay::Size = cay::Size::small, int steps = 0);
        void place (juce::Component&, int group, int page, std::function<bool()> when = {});
        void place (const char* id, int group, int page, std::function<bool()> when = {});
        void showPlacements();
        void setupLinks();                       // every control a MIDI LINK source can be dropped on
        juce::int64 tabsState() const;

        void timerCallback() override;
        void syncControls();
        void updateReadouts();
        void visibilityChanged() override   { if (isVisible()) { syncControls(); updateReadouts(); } }
        void choose (const juce::String& title, const juce::String& pattern, bool save, std::function<void (const juce::File&)>);
        juce::File exportFolder() const;
        void rememberFolder (const juce::File&);
        void savePatch();       // over the current patch file (or Save As when there is none)
        void savePatchAs();
        void showPresetMenu();
        void stepPreset (int delta);
        juce::String patchName() const;   // the patch file's name, or the instrument's
    };
}
