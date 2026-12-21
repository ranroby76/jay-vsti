// Jay - Capture tab
#include "CaptureTab.h"
#include "PluginProcessor.h"

namespace jay
{
    // =========================================================================
    // One synth slot
    // =========================================================================
    class CaptureTab::SlotRow final : public juce::Component
    {
    public:
        SlotRow (CaptureTab& t, int i) : tab (t), index (i)
        {
            loadBtn.onClick = [this] { tab.chooseAndLoad (index); };
            editBtn.onClick = [this] { tab.proc.rack.showEditor (index, this); };
            unloadBtn.onClick = [this] { tab.proc.rack.unload (index); refresh(); tab.updateSummary(); };
            muteBtn.setClickingTogglesState (true);
            muteBtn.onClick = [this] { tab.proc.rack.setMuted (index, muteBtn.getToggleState()); refresh(); tab.updateSummary(); };
            muteBtn.setTooltip ("Muted slots are not heard and not captured");
            editBtn.setTooltip ("Open the synth's own window (choose the patch there)");
            unloadBtn.setTooltip ("Remove the synth from this slot");

            nameBtn.onClick = [this] { if (tab.proc.rack.slot (index).isLoaded()) tab.proc.rack.showEditor (index, this);
                                       else tab.chooseAndLoad (index); };

            gain.setSliderStyle (juce::Slider::LinearHorizontal);
            gain.setScrollWheelEnabled (false);   // the wheel only scrolls
            gain.setRange (-36.0, 6.0, 0.1);
            gain.setTextBoxStyle (juce::Slider::TextBoxRight, false, 54, 18);
            gain.setTextValueSuffix (" dB");
            gain.setDoubleClickReturnValue (true, 0.0);
            gain.onValueChange = [this]
            {
                const float db = (float) gain.getValue();
                tab.proc.rack.slot (index).gain.store (db <= -35.9f ? 0.0f : juce::Decibels::decibelsToGain (db));
            };

            unloadBtn.setColour (juce::TextButton::buttonColourId, colours::red.darker (0.4f));
            for (auto* c : std::initializer_list<juce::Component*> { &loadBtn, &nameBtn, &editBtn, &muteBtn, &gain, &unloadBtn })
                addAndMakeVisible (c);
            refresh();
        }

        void refresh()
        {
            auto& s = tab.proc.rack.slot (index);
            const bool loaded = s.isLoaded();
            const bool busy = s.loading.load();
            nameBtn.setButtonText (busy ? "Loading..." : loaded ? s.name : "Empty - click to load a VSTi");
            nameBtn.setColour (juce::TextButton::textColourOffId, loaded ? (s.muted.load() ? colours::textDim : colours::gold) : colours::textDim);
            nameBtn.setColour (juce::TextButton::buttonColourId, loaded && ! s.muted.load() ? juce::Colour (0xff2f3a2f) : juce::Colour (0xff2a2a2a));
            editBtn.setEnabled (loaded);
            unloadBtn.setEnabled (loaded);
            muteBtn.setToggleState (s.muted.load(), juce::dontSendNotification);
            muteBtn.setColour (juce::TextButton::buttonOnColourId, colours::red);
            const float g = s.gain.load();
            gain.setValue (g <= 0.0f ? -36.0 : juce::Decibels::gainToDecibels (g), juce::dontSendNotification);
            const bool capturing = tab.proc.capture.running();
            loadBtn.setEnabled (! capturing && ! busy);
            unloadBtn.setEnabled (loaded && ! capturing);
            muteBtn.setEnabled (! capturing);
            repaint();
        }

        void paint (juce::Graphics& g) override
        {
            auto& s = tab.proc.rack.slot (index);
            auto r = getLocalBounds().toFloat().reduced (1.0f);
            g.setColour (colours::row);
            g.fillRoundedRectangle (r, 5.0f);
            const bool live = s.isLoaded() && ! s.muted.load();
            g.setColour (live ? colours::greenBright : colours::panelEdge);
            g.drawRoundedRectangle (r, 5.0f, live ? 1.6f : 1.0f);

            auto num = getLocalBounds().removeFromLeft (34).toFloat().reduced (5.0f, 8.0f);
            g.setColour (live ? colours::green : juce::Colour (0xff3a3a3a));
            g.fillRoundedRectangle (num, 4.0f);
            g.setColour (juce::Colours::white);
            g.setFont (juce::Font (juce::FontOptions (15.0f, juce::Font::bold)));
            g.drawText (juce::String (index + 1), num, juce::Justification::centred);
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (6, 8);
            r.removeFromLeft (30);
            loadBtn.setBounds (r.removeFromLeft (52));
            r.removeFromLeft (4);
            unloadBtn.setBounds (r.removeFromRight (26));
            r.removeFromRight (4);
            gain.setBounds (r.removeFromRight (150));
            r.removeFromRight (4);
            muteBtn.setBounds (r.removeFromRight (30));
            r.removeFromRight (4);
            editBtn.setBounds (r.removeFromRight (44));
            r.removeFromRight (4);
            nameBtn.setBounds (r);
        }

    private:
        CaptureTab& tab;
        const int index;
        juce::TextButton loadBtn { "Load" }, nameBtn, editBtn { "Edit" }, muteBtn { "M" }, unloadBtn { "X" };
        juce::Slider gain;
    };


    // =========================================================================
    // Tab
    // =========================================================================
    namespace
    {
        void setupLabel (juce::Label& l, const juce::String& text, juce::Component& parent)
        {
            l.setText (text, juce::dontSendNotification);
            l.setFont (juce::Font (juce::FontOptions (12.5f)));
            l.setColour (juce::Label::textColourId, colours::text);
            l.setJustificationType (juce::Justification::centredLeft);
            parent.addChildComponent (l);
        }

        void setupSlider (juce::Slider& s, double mn, double mx, double step, juce::Component& parent)
        {
            s.setSliderStyle (juce::Slider::LinearHorizontal);
            s.setRange (mn, mx, step);
            s.setScrollWheelEnabled (false);      // the wheel scrolls the page, never moves a slider
            s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 70, 20);
            parent.addChildComponent (s);
        }

        juce::String minutes (double secs)
        {
            if (secs < 90.0) return juce::String (juce::roundToInt (secs)) + " s";
            return juce::String (secs / 60.0, 1) + " min";
        }
    }

    CaptureTab::CaptureTab (JayProcessor& p)
        : proc (p), keyboard (p.captureSettings, p.keyboardState)
    {
        for (int i = 0; i < SlotRack::numSlots; ++i)
            addAndMakeVisible (rows.add (new SlotRow (*this, i)));

        proc.rack.onChange = [this]
        {
            for (auto* r : rows) r->refresh();
            updateSummary();
        };

        auto pageButton = [this] (juce::TextButton& b, int pg)
        {
            b.onClick = [this, pg] { showPage (pg); };
            addAndMakeVisible (b);
        };
        pageButton (keysPageBtn, 0);
        pageButton (settingsPageBtn, 1);

        savePresetBtn.setTooltip ("Save every capture setting - keys, E settings, zone edges and the Settings page - to a preset file");
        loadPresetBtn.setTooltip ("Load capture settings from a preset file (the instrument name is kept)");
        savePresetBtn.onClick = [this] { saveCapturePresetAs(); };
        loadPresetBtn.onClick = [this] { loadCapturePresetFrom(); };
        for (auto* b : { &loadPresetBtn, &savePresetBtn })
        {
            b->setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2f3a2f));
            addAndMakeVisible (b);
        }

        buildKeysPage();
        buildSettingsPage();

        // ---- Shared bottom ---------------------------------------------------------
        nameLabel.setText ("Patch name", juce::dontSendNotification);
        nameLabel.setFont (juce::Font (juce::FontOptions (12.5f)));
        addAndMakeVisible (nameLabel);
        nameEdit.setTextToShowWhenEmpty ("The name of the patch and its samples", colours::textDim);
        nameEdit.onTextChange = [this] { proc.captureSettings.name = nameEdit.getText(); };
        addAndMakeVisible (nameEdit);

        summary.setFont (juce::Font (juce::FontOptions (12.5f)));
        summary.setColour (juce::Label::textColourId, colours::cyan);
        summary.setJustificationType (juce::Justification::centredLeft);
        addAndMakeVisible (summary);

        captureBtn.setColour (juce::TextButton::buttonColourId, colours::green);
        captureBtn.setColour (juce::TextButton::textColourOffId, juce::Colours::white);
        captureBtn.onClick = [this]
        {
            pushUiToSettings();
            juce::String error;
            if (! proc.startCapture (error))
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Capture", error, "OK");
            for (auto* r : rows) r->refresh();
        };
        addAndMakeVisible (captureBtn);

        cancelBtn.setColour (juce::TextButton::buttonColourId, colours::red.darker (0.3f));
        cancelBtn.onClick = [this] { proc.capture.cancel(); };
        addAndMakeVisible (cancelBtn);

        progressBar.setPercentageDisplay (true);
        addAndMakeVisible (progressBar);
        progressText.setFont (juce::Font (juce::FontOptions (12.0f)));
        progressText.setColour (juce::Label::textColourId, colours::text);
        addAndMakeVisible (progressText);

        loadSettingsIntoUi();
        showPage (0);
        startTimerHz (15);
    }

    CaptureTab::~CaptureTab()
    {
        proc.rack.onChange = nullptr;
    }

    // ---- KEYS page ------------------------------------------------------------------
    void CaptureTab::buildKeysPage()
    {
        keyboard.onChange = [this] { settingsChanged(); };
        keyboard.onEditKey = [this] (int note, juce::Rectangle<int> r) { editKey (note, r); };
        keyboard.onDemoLimit = [this]
        {
            proc.setStatus ("Demo: up to " + juce::String (demoMaxKeys) + " keys - register Jay to capture more");
        };
        keyView.setViewedComponent (&keyboard, false);
        keyView.setScrollBarsShown (false, true);
        keyView.setScrollBarThickness (10);
        addChildComponent (keyView);

        clearKeys.setColour (juce::TextButton::buttonColourId, colours::red.darker (0.4f));
        clearKeys.onClick = [this]
        {
            proc.captureSettings.setKeys ({});
            proc.captureSettings.overrides.clear();
            settingsChanged();
        };
        addChildComponent (clearKeys);

        fillStep.addItem ("Every key", 1);
        fillStep.addItem ("Every 2nd key", 2);
        fillStep.addItem ("Every 3rd key", 3);
        fillStep.addItem ("Every 4th key", 4);
        fillStep.addItem ("Every 6th key", 6);
        fillStep.addItem ("Octaves", 12);
        fillStep.setSelectedId (3, juce::dontSendNotification);
        fillStep.setTooltip ("Quick fill: from the lowest to the highest chosen key (C2 to C7 when fewer than two are chosen)");
        addChildComponent (fillStep);
        fillBtn.setTooltip (fillStep.getTooltip());
        fillBtn.onClick = [this] { quickFill(); };
        addChildComponent (fillBtn);

        keysInfo.setFont (juce::Font (juce::FontOptions (12.5f)));
        keysInfo.setColour (juce::Label::textColourId, colours::gold);
        keysInfo.setJustificationType (juce::Justification::centredRight);
        addChildComponent (keysInfo);

        keysHelp.setText ("Click or drag over keys to choose the notes to sample (click again to remove).  Right-click a key to hear the synths.\n"
                          "Drag the yellow bars to change which keys a sample covers.  E = this key's own velocity layers, length, key shift and name.",
                          juce::dontSendNotification);
        keysHelp.setFont (juce::Font (juce::FontOptions (11.5f)));
        keysHelp.setColour (juce::Label::textColourId, colours::textDim);
        keysHelp.setJustificationType (juce::Justification::topLeft);
        addChildComponent (keysHelp);
    }

    void CaptureTab::quickFill()
    {
        auto& s = proc.captureSettings;
        int lo = 36, hi = 96;
        if (s.keys.size() >= 2) { lo = *s.keys.begin(); hi = *s.keys.rbegin(); }
        const int step = juce::jmax (1, fillStep.getSelectedId());
        std::set<int> k;
        for (int n = lo; n <= hi; n += step) k.insert (n);
        k.insert (hi);
        if (isDemo() && (int) k.size() > demoMaxKeys)      // the demo: 8 of them, spread over the range
        {
            const std::vector<int> all (k.begin(), k.end());
            k.clear();
            for (int i = 0; i < demoMaxKeys; ++i)
                k.insert (all[(size_t) juce::roundToInt ((double) i * (double) (all.size() - 1) / (double) (demoMaxKeys - 1))]);
            proc.setStatus ("Demo: up to " + juce::String (demoMaxKeys) + " keys - register Jay to capture more");
        }
        s.setKeys (k);
        settingsChanged();
    }

    void CaptureTab::editKey (int note, juce::Rectangle<int> areaInKeyboard)
    {
        auto* top = getTopLevelComponent();
        if (top == nullptr) return;
        auto panel = std::make_unique<KeyEditPanel> (proc.captureSettings, note,
            [sp = juce::Component::SafePointer<CaptureTab> (this)] { if (sp != nullptr) sp->settingsChanged(); });
        juce::CallOutBox::launchAsynchronously (std::move (panel), top->getLocalArea (&keyboard, areaInKeyboard), top);
    }

    void CaptureTab::editGlobalVelocity()
    {
        auto* top = getTopLevelComponent();
        if (top == nullptr) return;
        auto panel = std::make_unique<GlobalVelocityPanel> (proc.captureSettings,
            [sp = juce::Component::SafePointer<CaptureTab> (this)]
            {
                if (sp == nullptr) return;
                sp->velLayers.setValue (sp->proc.captureSettings.velocityLayers, juce::dontSendNotification);
                sp->updateVelEdit();
                sp->settingsChanged();
            });
        juce::CallOutBox::launchAsynchronously (std::move (panel), top->getLocalArea (&velEdit, velEdit.getLocalBounds()), top);
    }

    // The Edit button shows only with more than one layer, gold when the layers are not an even split
    void CaptureTab::updateVelEdit()
    {
        const auto& s = proc.captureSettings;
        velEdit.setVisible (page == 1 && s.velocityLayers > 1);
        const bool custom = ! s.globalLayersEven();
        velEdit.setColour (juce::TextButton::buttonColourId, custom ? colours::gold.darker (0.35f) : juce::Colour (0xff3a3a3a));
        velEdit.setColour (juce::TextButton::textColourOffId, custom ? juce::Colours::white : colours::text);
        velEdit.setTooltip (custom ? "Velocity layers: " + [&] { juce::StringArray a; for (auto& l : s.globalLayers()) a.add (juce::String (l.lo) + "-" + juce::String (l.hi)); return a.joinIntoString (", "); }()
                                          + " - click to edit"
                                   : "Set the lowest and highest velocity of each layer. Keys with their own layers (E) keep theirs.");
    }

    // ---- Capture presets -----------------------------------------------------------------
    void CaptureTab::saveCapturePresetAs()
    {
        pushUiToSettings();
        const auto& s = proc.captureSettings;
        const auto start = capturePresetsFolder().getChildFile (fileSafe (s.name.isNotEmpty() ? s.name : juce::String ("Capture")) + capturePresetExt);
        chooser = std::make_unique<juce::FileChooser> ("Save the capture settings as a preset", start, juce::String ("*") + capturePresetExt);
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                  | juce::FileBrowserComponent::warnAboutOverwriting,
            [this] (const juce::FileChooser& fc)
            {
                auto f = fc.getResult();
                if (f == juce::File()) return;
                f = f.withFileExtension (capturePresetExt);
                juce::String err;
                if (saveCapturePreset (proc.captureSettings, f, err))
                {
                    setCapturePresetsFolder (f.getParentDirectory());
                    proc.setStatus ("Saved capture preset " + f.getFileNameWithoutExtension());
                }
                else proc.setStatus (err);
            });
    }

    void CaptureTab::loadCapturePresetFrom()
    {
        chooser = std::make_unique<juce::FileChooser> ("Load a capture preset", capturePresetsFolder(), juce::String ("*") + capturePresetExt);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this] (const juce::FileChooser& fc)
            {
                const auto f = fc.getResult();
                if (f == juce::File() || proc.capture.running()) return;
                juce::String err;
                if (loadCapturePreset (proc.captureSettings, f, err))
                {
                    setCapturePresetsFolder (f.getParentDirectory());
                    loadSettingsIntoUi();
                    keyboard.repaint();
                    proc.setStatus ("Loaded capture preset " + f.getFileNameWithoutExtension());
                }
                else proc.setStatus (err);
            });
    }


    // ---- SETTINGS page ---------------------------------------------------------------
    void CaptureTab::buildSettingsPage()
    {
        auto& self = settingsContent;

        setupLabel (durLabel, "Note length", self);
        durMode.addItem ("Seconds", 1);   // "Bars" is added in loadSettingsIntoUi (registered only)
        durMode.onChange = [this]
        {
            const bool bars = durMode.getSelectedId() == 2;
            if (bars == proc.captureSettings.durationInBars) return;
            proc.captureSettings.durationInBars = bars;
            loadSettingsIntoUi();
            settingsChanged();
        };
        self.addChildComponent (durMode);
        setupSlider (duration, 0.1, 30.0, 0.1, self);

        setupLabel (sigLabel, "Time signature", self);
        for (int i = 1; i <= 16; ++i) sigNum.addItem (juce::String (i), i);
        for (int d : { 1, 2, 4, 8, 16, 32 }) sigDen.addItem (juce::String (d), d);
        sigNum.setTooltip ("Beats per bar - for note lengths in bars, and the synths' clock");
        sigDen.setTooltip (sigNum.getTooltip());
        self.addChildComponent (sigNum);
        self.addChildComponent (sigDen);
        slashLabel.setText ("/", juce::dontSendNotification);
        slashLabel.setJustificationType (juce::Justification::centred);
        self.addChildComponent (slashLabel);

        setupLabel (tempoLabel, "Synth tempo", self);
        hostTempo.setTooltip ("Give the synths the DAW's tempo (tempo-synced arps, gates and LFOs)");
        self.addChildComponent (hostTempo);
        setupSlider (bpm, 30.0, 300.0, 0.1, self);
        bpm.setTextValueSuffix (" bpm");

        setupLabel (bpmLayersLabel, "BPM layers", self);
        bpmLayers.setInputRestrictions (0, "0123456789, ");
        bpmLayers.setTextToShowWhenEmpty ("e.g. 80, 120, 160   (empty = one pass)", colours::textDim);
        bpmLayers.setTooltip ("Capture everything once per tempo. The Play tab picks the layer nearest the song's tempo. "
                              "A patch keeps every tempo; Export SFZ writes one SFZ per tempo.");
        bpmLayers.onReturnKey = [this] { pushUiToSettings(); loadSettingsIntoUi(); };
        bpmLayers.onFocusLost = [this] { pushUiToSettings(); loadSettingsIntoUi(); };
        bpmLayers.onTextChange = [this] { pushUiToSettings(); };
        self.addChildComponent (bpmLayers);

        setupLabel (velLabel, "Velocity layers", self);
        setupSlider (velLayers, 1, 8, 1, self);
        velLayers.setTooltip ("How many velocity layers every key gets (keys with their own layers keep theirs)");
        velEdit.onClick = [this] { editGlobalVelocity(); };
        self.addChildComponent (velEdit);
        setupLabel (rrLabel, "Round robins", self);
        setupSlider (roundRobins, 1, 4, 1, self);
        setupLabel (chanLabel, "MIDI channel", self);
        for (int c = 1; c <= 16; ++c) chanBox.addItem (juce::String (c), c);
        self.addChildComponent (chanBox);

        setupLabel (channelsLabel, "Channels", self);
        channelsBox.addItem ("Stereo", 1);
        channelsBox.addItem ("Mono (Left)", 2);
        channelsBox.addItem ("Mono (L+R mix)", 3);
        channelsBox.setTooltip ("Mono halves the memory and the file sizes");
        self.addChildComponent (channelsBox);

        setupLabel (speedLabel, "Speed", self);
        for (auto* b : { &realTimeBtn, &turboBtn })
        {
            b->setClickingTogglesState (true);
            b->setRadioGroupId (0x4a41);
            b->setColour (juce::TextButton::buttonOnColourId, colours::green);
            b->onClick = [this] { pushUiToSettings(); };
            self.addChildComponent (b);
        }
        realTimeBtn.setTooltip ("Plays every note at normal speed. For synths that misbehave when rendered faster than real time. "
                                "The synths' windows stay open.");
        turboBtn.setTooltip ("Renders as fast as the synths can go (offline). Usually many times faster than real time.");

        setupLabel (tailLabel, "Max release tail", self);
        setupSlider (tail, 0.1, 20.0, 0.1, self);
        tail.setTextValueSuffix (" s");
        tail.setSkewFactorFromMidPoint (3.0);
        setupLabel (thresholdLabel, "Silence below", self);
        setupSlider (threshold, -96.0, -30.0, 1.0, self);
        threshold.setTextValueSuffix (" dB");

        noKeyRanges.setTooltip ("Every sample plays on its own key only, at its own pitch (drum kits, effects, chord stabs)");
        fillGaps.setTooltip ("The lowest sample reaches down to key 0, the highest up to key 127");
        normalize.setTooltip ("One gain for the whole instrument so the loudest sample peaks at -1 dB (keeps the dynamics between layers)");
        trimStart.setTooltip ("Cut the silence before each sample starts");
        autoLoop.setTooltip ("Find a crossfaded sustain loop in every sample, so notes can be held longer than they were captured");
        unloadAfter.setTooltip ("Remove the synths once the capture is done, to free CPU and memory");
        saveToFolder.setTooltip ("Each capture is also written to the samples folder as a patch (.frb) - samples and Play tab settings");

        for (auto* s : { &duration, &bpm, &velLayers, &roundRobins, &tail, &threshold })
            s->onValueChange = [this] { pushUiToSettings(); };
        for (auto* c : { &sigNum, &sigDen, &chanBox, &channelsBox })
            c->onChange = [this] { pushUiToSettings(); };
        for (auto* t : { &hostTempo, &noKeyRanges, &fillGaps, &normalize, &trimStart, &autoLoop, &unloadAfter, &saveToFolder })
        {
            t->onClick = [this] { pushUiToSettings(); };
            self.addChildComponent (t);
        }

        setupLabel (folderLabel, "Samples folder", self);
        folderPath.setFont (juce::Font (juce::FontOptions (12.0f)));
        folderPath.setColour (juce::Label::textColourId, colours::gold);
        folderPath.setColour (juce::Label::backgroundColourId, juce::Colour (0xff15151a));
        folderPath.setMinimumHorizontalScale (0.6f);
        self.addChildComponent (folderPath);
        chooseFolder.onClick = [this]
        {
            chooser = std::make_unique<juce::FileChooser> ("Choose the samples folder", samplesFolder());
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                [this] (const juce::FileChooser& fc)
                {
                    const auto f = fc.getResult();
                    if (f == juce::File()) return;
                    setSamplesFolder (f);
                    folderPath.setText (samplesFolder().getFullPathName(), juce::dontSendNotification);
                });
        };
        self.addChildComponent (chooseFolder);
        openFolder.onClick = [] { samplesFolder().startAsProcess(); };
        self.addChildComponent (openFolder);
        folderPath.setText (samplesFolder().getFullPathName(), juce::dontSendNotification);
        folderPath.setTooltip ("Captures and exports go here. Remembered for next time.");

        for (auto* c : settingsContent.getChildren()) c->setVisible (true);
        settingsView.setViewedComponent (&settingsContent, false);
        settingsView.setScrollBarsShown (true, false);
        settingsView.setScrollBarThickness (10);
        addChildComponent (settingsView);
    }

    void CaptureTab::showPage (int pg)
    {
        page = juce::jlimit (0, 1, pg);
        auto style = [] (juce::TextButton& b, bool on)
        {
            b.setColour (juce::TextButton::buttonColourId, on ? colours::gold.darker (0.35f) : juce::Colour (0xff333333));
            b.setColour (juce::TextButton::textColourOffId, on ? juce::Colours::white : colours::textDim);
        };
        style (keysPageBtn, page == 0);
        style (settingsPageBtn, page == 1);

        const bool k = page == 0;
        for (auto* c : std::initializer_list<juce::Component*> { &keyView, &clearKeys, &fillStep, &fillBtn, &keysInfo, &keysHelp })
            c->setVisible (k);
        settingsView.setVisible (! k);
        updateVelEdit();
        resized();
        repaint();
    }

    // ---- Settings <-> UI ---------------------------------------------------------------
    void CaptureTab::loadSettingsIntoUi()
    {
        const auto& s = proc.captureSettings;
        nameEdit.setText (s.name, juce::dontSendNotification);

        // the demo: notes in seconds only, no Bars in the list
        if (isDemo() && s.durationInBars) proc.captureSettings.durationInBars = false;
        if (durMode.getNumItems() != (isDemo() ? 1 : 2))
        {
            durMode.clear (juce::dontSendNotification);
            durMode.addItem ("Seconds", 1);
            if (! isDemo()) durMode.addItem ("Bars", 2);
        }
        durMode.setTooltip (isDemo() ? "Note length in seconds (in bars, at the capture tempo, once Jay is registered)"
                                     : "Note length in seconds, or in bars at the capture tempo and time signature");
        durMode.setSelectedId (s.durationInBars ? 2 : 1, juce::dontSendNotification);
        if (s.durationInBars)
        {
            duration.setRange (0.25, 16.0, 0.25);
            duration.setSkewFactor (1.0);
            duration.setTextValueSuffix (" bars");
            duration.setValue (s.bars, juce::dontSendNotification);
        }
        else
        {
            duration.setRange (0.1, 30.0, 0.1);
            duration.setSkewFactorFromMidPoint (3.0);
            duration.setTextValueSuffix (" s");
            duration.setValue (s.holdSec, juce::dontSendNotification);
        }
        sigNum.setSelectedId (s.timeSigNum, juce::dontSendNotification);
        sigDen.setSelectedId (s.timeSigDen, juce::dontSendNotification);
        hostTempo.setToggleState (s.useHostTempo, juce::dontSendNotification);
        bpm.setValue (s.bpm, juce::dontSendNotification);
        bpm.setEnabled (! s.useHostTempo);

        juce::StringArray b;
        for (int v : s.parsedBpmLayers()) b.add (juce::String (v));
        if (! bpmLayers.hasKeyboardFocus (true)) bpmLayers.setText (b.joinIntoString (", "), juce::dontSendNotification);

        velLayers.setValue (s.velocityLayers, juce::dontSendNotification);
        updateVelEdit();
        roundRobins.setValue (s.roundRobins, juce::dontSendNotification);
        chanBox.setSelectedId (s.midiChannel, juce::dontSendNotification);
        channelsBox.setSelectedId (s.channels + 1, juce::dontSendNotification);
        realTimeBtn.setToggleState (s.speed == CaptureSettings::realTime, juce::dontSendNotification);
        turboBtn.setToggleState (s.speed == CaptureSettings::turbo, juce::dontSendNotification);
        tail.setValue (s.maxTailSec, juce::dontSendNotification);
        threshold.setValue (s.thresholdDb, juce::dontSendNotification);
        noKeyRanges.setToggleState (s.noKeyRanges, juce::dontSendNotification);
        fillGaps.setToggleState (s.fillGaps, juce::dontSendNotification);
        fillGaps.setEnabled (! s.noKeyRanges);
        normalize.setToggleState (s.normalize, juce::dontSendNotification);
        trimStart.setToggleState (s.trimStart, juce::dontSendNotification);
        autoLoop.setToggleState (s.autoLoop, juce::dontSendNotification);
        autoLoop.setEnabled (! s.durationInBars);
        unloadAfter.setToggleState (s.unloadAfter, juce::dontSendNotification);
        saveToFolder.setToggleState (s.saveToFolder, juce::dontSendNotification);
        settingsChanged();
    }

    void CaptureTab::pushUiToSettings()
    {
        auto& s = proc.captureSettings;
        s.name = nameEdit.getText();
        if (s.durationInBars) s.bars = (float) duration.getValue();
        else                  s.holdSec = (float) duration.getValue();
        s.timeSigNum = juce::jmax (1, sigNum.getSelectedId());
        s.timeSigDen = juce::jmax (1, sigDen.getSelectedId());
        s.useHostTempo = hostTempo.getToggleState();
        s.bpm = (float) bpm.getValue();
        s.bpmLayers = bpmLayers.getText();
        if ((int) velLayers.getValue() != s.velocityLayers)   // a new count: even layers
            s.setGlobalLayers (evenLayers ((int) velLayers.getValue()));
        updateVelEdit();
        s.roundRobins = (int) roundRobins.getValue();
        s.midiChannel = juce::jmax (1, chanBox.getSelectedId());
        s.channels = juce::jmax (0, channelsBox.getSelectedId() - 1);
        s.speed = realTimeBtn.getToggleState() ? CaptureSettings::realTime : CaptureSettings::turbo;
        s.maxTailSec = (float) tail.getValue();
        s.thresholdDb = (float) threshold.getValue();
        const bool zonesChanged = s.noKeyRanges != noKeyRanges.getToggleState() || s.fillGaps != fillGaps.getToggleState();
        s.noKeyRanges = noKeyRanges.getToggleState();
        s.fillGaps = fillGaps.getToggleState();
        s.normalize = normalize.getToggleState();
        s.trimStart = trimStart.getToggleState();
        s.autoLoop = autoLoop.getToggleState();
        s.unloadAfter = unloadAfter.getToggleState();
        s.saveToFolder = saveToFolder.getToggleState();
        bpm.setEnabled (! s.useHostTempo);
        fillGaps.setEnabled (! s.noKeyRanges);
        if (zonesChanged) keyboard.repaint();
        settingsChanged();
    }

    void CaptureTab::settingsChanged()
    {
        const auto& s = proc.captureSettings;
        int custom = 0;
        for (auto& [k, o] : s.overrides) if (s.keys.count (k) && o.any()) ++custom;
        keysInfo.setText (juce::String ((int) s.keys.size()) + " key" + (s.keys.size() == 1 ? "" : "s")
                          + (custom > 0 ? "  |  " + juce::String (custom) + " with own settings" : juce::String()),
                          juce::dontSendNotification);
        keyboard.repaint();
        updateSummary();
    }

    void CaptureTab::updateSummary()
    {
        const auto& s = proc.captureSettings;
        const double tempo = s.useHostTempo ? proc.getHostBpm() : (double) s.bpm;
        juce::String err;
        const auto takes = buildTakes (s, tempo, err);
        const int synths = proc.rack.numAudible();

        juce::String t;
        if (takes.empty()) t = err;
        else
        {
            const double secs = estimateSeconds (s, tempo);
            t << (int) takes.size() << " samples  |  up to " << minutes (secs) << " of audio";
            if (s.speed == CaptureSettings::realTime) t << " (real time: takes as long)";
            const auto layers = s.parsedBpmLayers();
            if (layers.empty()) t << "  |  " << juce::String (tempo, 1) << " bpm";
            else                t << "  |  " << (int) layers.size() << " tempos";
            t << "  |  " << (synths == 0 ? juce::String ("no synth to capture")
                                         : juce::String (synths) + " synth" + (synths > 1 ? "s" : "") + " layered");
        }
        summary.setText (t, juce::dontSendNotification);
    }

    void CaptureTab::chooseAndLoad (int slot)
    {
        chooser = std::make_unique<juce::FileChooser> ("Load a VSTi into slot " + juce::String (slot + 1),
                                                       defaultPluginFolder(), pluginFilePatterns());
        const auto chooserFlags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                                | juce::FileBrowserComponent::canSelectDirectories;   // .vst3 bundles are folders on some systems
        chooser->launchAsync (chooserFlags, [this, slot] (const juce::FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (f == juce::File() || ! f.exists()) return;
            proc.rack.loadAsync (slot, f, [this, slot] (const juce::String& error)
            {
                if (error.isNotEmpty())
                    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                            "Slot " + juce::String (slot + 1), error, "OK");
                else
                    proc.rack.showEditor (slot, rows[slot]);
            });
            rows[slot]->refresh();
        });
    }

    void CaptureTab::timerCallback()
    {
        auto& c = proc.capture;
        const bool running = c.running();
        captureBtn.setEnabled (! running);
        cancelBtn.setEnabled (running);
        loadPresetBtn.setEnabled (! running);

        if (running)
        {
            const int total = juce::jmax (1, c.takesTotal());
            progress = (double) c.takesDone() / (double) total;
            const int note = c.currentNote();
            juce::String t = "Sample " + juce::String (juce::jmin (c.takesDone() + 1, total)) + " of " + juce::String (total);
            if (note >= 0) t << "   " << noteName (note) << "  vel " << c.currentVelocity();
            if (c.currentBpm() > 0) t << "  @ " << c.currentBpm() << " bpm";
            progressText.setText (t, juce::dontSendNotification);
        }
        else
        {
            progress = 0.0;
        }

        if (wasRunning != running)
        {
            wasRunning = running;
            for (auto* r : rows) r->refresh();
            if (! running) progressText.setText ({}, juce::dontSendNotification);
        }

        // Host tempo can change while the tab is open
        if (proc.captureSettings.useHostTempo) updateSummary();
    }

    // ---- Layout ----------------------------------------------------------------------
    void CaptureTab::paint (juce::Graphics& g)
    {
        g.fillAll (colours::background);
        for (auto area : { slotsArea, panelArea })
        {
            g.setColour (colours::panel);
            g.fillRoundedRectangle (area.toFloat(), 6.0f);
            g.setColour (colours::panelEdge);
            g.drawRoundedRectangle (area.toFloat(), 6.0f, 1.0f);
        }
        g.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
        g.setColour (colours::gold);
        g.drawText ("SYNTH SLOTS", slotsArea.getX() + 12, slotsArea.getY() + 6, 200, 20, juce::Justification::centredLeft);
        g.drawText ("CAPTURE", panelArea.getX() + 12, panelArea.getY() + 8, 100, 20, juce::Justification::centredLeft);
        g.setFont (juce::Font (juce::FontOptions (11.5f)));
        g.setColour (colours::textDim);
        g.drawText ("Unmuted slots play together and are captured as one instrument",
                    slotsArea.getX() + 120, slotsArea.getY() + 6, slotsArea.getWidth() - 130, 20, juce::Justification::centredRight);

        g.setColour (juce::Colour (0xff1c1c1c));
        g.fillRoundedRectangle (pageArea.toFloat(), 5.0f);
    }

    void CaptureTab::resized()
    {
        auto r = getLocalBounds().reduced (8);
        slotsArea = r.removeFromLeft (slotsW);
        r.removeFromLeft (8);
        panelArea = r;

        auto s = slotsArea.reduced (8);
        s.removeFromTop (26);
        const int rowH = s.getHeight() / SlotRack::numSlots;
        for (auto* row : rows) row->setBounds (s.removeFromTop (rowH).withTrimmedBottom (3));

        auto a = panelArea.reduced (10, 8);
        auto top = a.removeFromTop (26);
        top.removeFromLeft (90);
        keysPageBtn.setBounds (top.removeFromLeft (120));
        top.removeFromLeft (4);
        settingsPageBtn.setBounds (top.removeFromLeft (120));
        savePresetBtn.setBounds (top.removeFromRight (104));
        top.removeFromRight (4);
        loadPresetBtn.setBounds (top.removeFromRight (104));
        a.removeFromTop (6);

        // Shared bottom
        auto bottom = a.removeFromBottom (118);
        {
            auto ln = bottom.removeFromTop (26);
            nameLabel.setBounds (ln.removeFromLeft (84));
            nameEdit.setBounds (ln.reduced (0, 1));
        }
        bottom.removeFromTop (4);
        summary.setBounds (bottom.removeFromTop (20));
        bottom.removeFromTop (4);
        progressText.setBounds (bottom.removeFromBottom (18));
        progressBar.setBounds (bottom.removeFromBottom (16));
        bottom.removeFromBottom (4);
        cancelBtn.setBounds (bottom.removeFromRight (100));
        bottom.removeFromRight (8);
        captureBtn.setBounds (bottom);

        a.removeFromBottom (6);
        pageArea = a;
        if (page == 0) layoutKeysPage (a.reduced (8));
        else           layoutSettingsPage (a.reduced (10, 8));
    }

    void CaptureTab::layoutKeysPage (juce::Rectangle<int> a)
    {
        auto tools = a.removeFromTop (26);
        clearKeys.setBounds (tools.removeFromLeft (90));
        tools.removeFromLeft (12);
        fillStep.setBounds (tools.removeFromLeft (140));
        tools.removeFromLeft (4);
        fillBtn.setBounds (tools.removeFromLeft (50));
        keysInfo.setBounds (tools);
        a.removeFromTop (6);

        keyView.setBounds (a.removeFromTop (SamplingKeyboard::graphH + SamplingKeyboard::keysH + keyView.getScrollBarThickness()));
        a.removeFromTop (6);
        keysHelp.setBounds (a);

        if (! keyViewPlaced && keyView.getWidth() > 0)   // first time: start the view at C1
        {
            keyViewPlaced = true;
            keyView.setViewPosition (keyboard.xOfNote (24) - 12, 0);
        }
    }

    void CaptureTab::layoutSettingsPage (juce::Rectangle<int> a)
    {
        // One column, left aligned, one box per category; the view scrolls when the window is short
        settingsView.setBounds (a);
        const int w = a.getWidth() - settingsView.getScrollBarThickness() - 4;
        const int lh = 26, gap = 6, lw = 130, sw = 330, pad = 10, titleH = 22;

        auto& boxes = settingsContent.boxes;
        boxes.clear();
        int y = 0;
        juce::Rectangle<int> box;
        auto begin = [&] (const char* title)
        {
            box = { 0, y, w, 0 };
            boxes.push_back ({ box, title });
            y += titleH;
        };
        auto end = [&]
        {
            y += pad - gap;
            boxes.back().area.setBottom (y);
            y += 10;                                   // between boxes
        };
        auto line = [&]
        {
            juce::Rectangle<int> ln (pad + 4, y, w - 2 * pad - 4, lh);
            y += lh + gap;
            return ln;
        };
        auto row = [&] (juce::Label& l)                // the caption, then the controls from the same x
        {
            auto ln = line();
            l.setBounds (ln.removeFromLeft (lw));
            return ln;
        };

        begin ("TIMING");
        {
            auto ln = row (durLabel);
            duration.setBounds (ln.removeFromLeft (sw));
            ln.removeFromLeft (10);
            durMode.setBounds (ln.removeFromLeft (100).reduced (0, 1));
        }
        {
            auto ln = row (sigLabel);
            sigNum.setBounds (ln.removeFromLeft (64));
            slashLabel.setBounds (ln.removeFromLeft (18));
            sigDen.setBounds (ln.removeFromLeft (64));
        }
        {
            auto ln = row (tempoLabel);
            bpm.setBounds (ln.removeFromLeft (sw));
            ln.removeFromLeft (10);
            hostTempo.setBounds (ln.removeFromLeft (120));
        }
        bpmLayers.setBounds (row (bpmLayersLabel).removeFromLeft (sw).reduced (0, 1));
        end();

        begin ("LAYERS");
        {
            auto ln = row (velLabel);
            velLayers.setBounds (ln.removeFromLeft (sw));
            ln.removeFromLeft (10);
            velEdit.setBounds (ln.removeFromLeft (56).reduced (0, 1));
        }
        roundRobins.setBounds (row (rrLabel).removeFromLeft (sw));
        chanBox.setBounds (row (chanLabel).removeFromLeft (70));
        end();

        begin ("RECORDING");
        channelsBox.setBounds (row (channelsLabel).removeFromLeft (180));
        {
            auto ln = row (speedLabel);
            realTimeBtn.setBounds (ln.removeFromLeft (120));
            ln.removeFromLeft (4);
            turboBtn.setBounds (ln.removeFromLeft (120));
        }
        tail.setBounds (row (tailLabel).removeFromLeft (sw));
        threshold.setBounds (row (thresholdLabel).removeFromLeft (sw));
        end();

        begin ("KEYS AND SAMPLES");
        for (auto* t : { &noKeyRanges, &fillGaps, &normalize, &trimStart, &autoLoop, &unloadAfter })
            t->setBounds (line().removeFromLeft (440));
        end();

        begin ("SAMPLES FOLDER");
        {
            auto ln = row (folderLabel);
            openFolder.setBounds (ln.removeFromRight (150));
            ln.removeFromRight (4);
            chooseFolder.setBounds (ln.removeFromRight (84));
            ln.removeFromRight (6);
            folderPath.setBounds (ln);
        }
        saveToFolder.setBounds (line().removeFromLeft (440));
        end();

        settingsContent.setSize (w, y);
        settingsContent.repaint();
    }

    void CaptureTab::SettingsContent::paint (juce::Graphics& g)
    {
        for (auto& b : boxes)
        {
            const auto r = b.area.toFloat().reduced (0.5f);
            g.setColour (juce::Colour (0xff242424));
            g.fillRoundedRectangle (r, 5.0f);
            g.setColour (colours::panelEdge);
            g.drawRoundedRectangle (r, 5.0f, 1.0f);
            g.setColour (colours::gold);
            g.setFont (juce::Font (juce::FontOptions (11.5f, juce::Font::bold)));
            g.drawText (b.title, b.area.getX() + 14, b.area.getY() + 4, b.area.getWidth() - 28, 16, juce::Justification::centredLeft);
        }
    }
}
