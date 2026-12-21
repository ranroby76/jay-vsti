// Jay - Capture tab: 8 synth slots (left), and the capture panel (right) with
// two tabs: KEYS (the sampling keyboard) and SETTINGS.
#pragma once

#include <JuceHeader.h>
#include "JayLookAndFeel.h"
#include "SamplingKeyboard.h"

class JayProcessor;

namespace jay
{
    class CaptureTab final : public juce::Component, private juce::Timer
    {
    public:
        explicit CaptureTab (JayProcessor&);
        ~CaptureTab() override;

        void paint (juce::Graphics&) override;
        void resized() override;

        static constexpr int slotsW = 560;
        void showPage (int page);       // 0 keys, 1 settings

        void loadSettingsIntoUi();
    private:
        class SlotRow;

        JayProcessor& proc;
        juce::OwnedArray<SlotRow> rows;
        std::unique_ptr<juce::FileChooser> chooser;
        int page = 0;

        juce::TextButton keysPageBtn { "KEYS" }, settingsPageBtn { "SETTINGS" };
        juce::TextButton loadPresetBtn { "Load preset" }, savePresetBtn { "Save preset" };
        void saveCapturePresetAs();
        void loadCapturePresetFrom();

        // ---- KEYS page ----------------------------------------------------------
        SamplingKeyboard keyboard;
        juce::Viewport keyView;
        juce::TextButton clearKeys { "Clear keys" }, fillBtn { "Fill" };
        juce::ComboBox fillStep;
        juce::Label keysInfo, keysHelp;
        bool keyViewPlaced = false;

        // ---- SETTINGS page ----------------------------------------------------------
        juce::Label durLabel, sigLabel, tempoLabel, bpmLayersLabel, velLabel, rrLabel, chanLabel,
                    channelsLabel, speedLabel, tailLabel, thresholdLabel, folderLabel, slashLabel;
        // One column of boxes (one per category) in a scrolling view
        struct SettingsContent final : juce::Component
        {
            struct Box { juce::Rectangle<int> area; juce::String title; };
            std::vector<Box> boxes;
            void paint (juce::Graphics&) override;
        };
        SettingsContent settingsContent;
        juce::Viewport settingsView;
        juce::ComboBox durMode;                                  // Seconds / Bars
        juce::TextButton velEdit { "Edit" };
        juce::Slider duration, bpm, velLayers, roundRobins, tail, threshold;
        juce::ComboBox sigNum, sigDen, chanBox, channelsBox;
        juce::ToggleButton hostTempo { "Host tempo" };
        juce::TextEditor bpmLayers;
        juce::TextButton realTimeBtn { "Real-time" }, turboBtn { "Turbo" };
        juce::ToggleButton noKeyRanges { "Don't use key ranges" }, fillGaps { "Fill key gaps" },
                           normalize { "Normalize" }, trimStart { "Trim start" }, autoLoop { "Auto loop" },
                           unloadAfter { "Unload synths after" }, saveToFolder { "Save every capture to the folder as a patch (.frb)" };
        juce::Label folderPath;
        juce::TextButton chooseFolder { "Choose..." }, openFolder { "Open samples folder" };

        // ---- Shared bottom --------------------------------------------------------
        juce::Label nameLabel, summary, progressText;
        juce::TextEditor nameEdit;
        juce::TextButton captureBtn { "CAPTURE" }, cancelBtn { "Cancel" };
        double progress = 0.0;
        juce::ProgressBar progressBar { progress };
        bool wasRunning = false;

        juce::Rectangle<int> slotsArea, panelArea, pageArea;

        void buildKeysPage();
        void buildSettingsPage();
        void pushUiToSettings();
        void settingsChanged();         // keys or settings changed: refresh what depends on them
        void updateSummary();
        void timerCallback() override;
        void chooseAndLoad (int slot);
        void editKey (int note, juce::Rectangle<int> areaInKeyboard);
        void editGlobalVelocity();
        void updateVelEdit();
        void quickFill();
        void layoutKeysPage (juce::Rectangle<int>);
        void layoutSettingsPage (juce::Rectangle<int>);

        friend class SlotRow;
    };
}
