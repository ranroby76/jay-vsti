// Jay - Play tab (the SFZ Player's controls and Cayman's effects, as a Cayman-style panel)
#include "PlayTab.h"
#include "PluginProcessor.h"

namespace jay
{
    namespace
    {
        // values as the knobs show them while turned (the caption names the control)
        juce::String fmtMs (float ms)
        {
            if (ms >= 1000.0f) return juce::String (ms / 1000.0f, ms >= 10000.0f ? 0 : 2) + " s";
            return juce::String (ms, ms < 10.0f ? 1 : 0) + " ms";
        }
        juce::String fmtHz (float hz)     { return hz >= 1000.0f ? juce::String (hz / 1000.0f, 1) + " kHz" : juce::String (juce::roundToInt (hz)) + " Hz"; }
        juce::String fmtRate (float hz)   { return juce::String (hz, hz < 10.0f ? 2 : 1) + " Hz"; }
        juce::String fmtPct (float v)     { return juce::String (juce::roundToInt (v * 100.0f)) + " %"; }
        juce::String fmtSigned (float v)  { const int i = juce::roundToInt (v * 100.0f); return (i > 0 ? "+" : "") + juce::String (i) + " %"; }
        juce::String fmtKeytrack (float v) { return juce::String (juce::roundToInt (v)) + " %"; }
        juce::String fmtCents (float v)   { const int i = juce::roundToInt (v); return (i > 0 ? "+" : "") + juce::String (i) + " ct"; }
        juce::String fmtSemis (float v)   { return (v > 0.04f ? "+" : "") + juce::String (v, 1) + " st"; }
        juce::String fmtBend (float v)    { return juce::String (juce::roundToInt (v)) + " st"; }

        juce::File lastFolderFile()
        {
            return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                       .getChildFile ("Fanan").getChildFile ("Jay").getChildFile ("last folder.txt");
        }

        juce::StringArray filterNames()
        {
            juce::StringArray s;
            for (auto* n : caymanflt::names) s.add (n);
            return s;
        }

        juce::StringArray destinationNames()
        {
            juce::StringArray s;
            for (auto& d : SamplerEngine::destinations) s.add (d.name);
            return s;
        }

        constexpr int groupAlways = 0, groupColumn = 1, groupFx = 2;
        enum FxPage { fxLfo1, fxLfo2, fxVibration, fxChorus, fxPhaser, fxWah, fxVowel, fxDelay, fxReverb };
    }

    // Everything that doesn't move - the plate, its sections, the glass - drawn once into an image
    class PlayTabBackdrop final : public juce::Component
    {
    public:
        explicit PlayTabBackdrop (std::function<void (juce::Graphics&)> fn) : draw (std::move (fn))
        {
            setInterceptsMouseClicks (false, false);
            setBufferedToImage (true);
        }
        void paint (juce::Graphics& g) override { draw (g); }

    private:
        std::function<void (juce::Graphics&)> draw;
    };

    float PlayTab::Control::toParam (double v) const
    {
        if (direct) return (float) v;
        const float t = juce::jlimit (0.0f, 1.0f, (float) v / 100.0f);
        if (log)
        {
            const float a = std::log (juce::jmax (mn, 0.01f)), b = std::log (juce::jmax (mx, 0.02f));
            return std::exp (a + t * (b - a));
        }
        return mn + t * (mx - mn);
    }

    double PlayTab::Control::fromParam (float p) const
    {
        if (direct) return (double) p;
        if (log)
        {
            const float a = std::log (juce::jmax (mn, 0.01f)), b = std::log (juce::jmax (mx, 0.02f));
            return (double) juce::jlimit (0.0f, 1.0f, (std::log (juce::jmax (p, 0.01f)) - a) / (b - a)) * 100.0;
        }
        return (double) juce::jlimit (0.0f, 1.0f, (p - mn) / (mx - mn)) * 100.0;
    }

    // ---- Controls ------------------------------------------------------------------------
    PlayTab::Control& PlayTab::add (const juce::String& id, const juce::String& caption, std::atomic<float>& param,
                                    float mn, float mx, bool log, std::function<juce::String (float)> fmt, cay::Size size)
    {
        auto* c = controls.add (new Control());
        auto knob = std::make_unique<cay::Knob>();
        knob->setCaption (caption);
        knob->setLook (cay::Mark::slate, size, {});
        c->slider = std::move (knob);
        c->get = [&param] { return param.load(); };
        c->set = [&param] (float v) { param.store (v); };
        c->format = std::move (fmt);
        c->mn = mn; c->mx = mx; c->log = log;
        c->paramPtr = &param;

        auto& s = *c->slider;
        s.setRange (0.0, 100.0, 0.0);
        s.textFromValueFunction = [c] (double v) { return c->format (c->toParam (v)); };
        s.valueFromTextFunction = [c] (const juce::String& t) { return c->fromParam (t.getFloatValue()); };
        s.onValueChange = [c] { c->set (c->toParam (c->slider->getValue())); };
        s.setValue (c->fromParam (c->get()), juce::dontSendNotification);
        addAndMakeVisible (s);
        byId[id] = c;
        return *c;
    }

    // A knob the matrix can move: its range is the destination's, so the knob shows where it is now
    PlayTab::Control& PlayTab::addDestination (const juce::String& id, const juce::String& caption, std::atomic<float>& param,
                                               SamplerEngine::Destination d, std::function<juce::String (float)> fmt, cay::Size size)
    {
        const auto& spec = SamplerEngine::destinations[d];
        auto& c = add (id, caption, param, spec.mn, spec.mx, spec.log, std::move (fmt), size);
        if (auto* k = dynamic_cast<cay::Knob*> (c.slider.get()))
            k->modulation = [this, d] { return proc.sampler.modulation (d); };
        return c;
    }

    // A knob that picks from a list (a wave, a note value): its caption is the choice's name
    PlayTab::Control& PlayTab::addChoice (const juce::String& id, const juce::String& caption, std::atomic<int>& param,
                                          const char* const* names, int count)
    {
        static std::atomic<float> unused;
        auto& c = add (id, caption, unused, 0.0f, (float) (count - 1), false, {}, cay::Size::mini);
        c.direct = true;
        c.get = [&param] { return (float) param.load(); };
        c.paramPtr = &param;
        c.set = [&param] (float v) { param.store (juce::roundToInt (v)); };
        c.format = [names, count] (float v) { return juce::String (names[juce::jlimit (0, count - 1, juce::roundToInt (v))]); };
        c.slider->setRange (0, count - 1, 1);
        c.slider->setValue (c.get(), juce::dontSendNotification);
        if (auto* k = dynamic_cast<cay::Knob*> (c.slider.get()))
        {
            k->setNamesValue (true);
            k->setLook (cay::Mark::slate, cay::Size::mini, {}, count - 1);
        }
        return c;
    }

    // A value on the glass, moving over the parameter's own range in `step`s
    PlayTab::Control& PlayTab::addBox (const juce::String& id, std::atomic<float>& param, float mn, float mx, double step,
                                       std::function<juce::String (float)> fmt)
    {
        auto* c = controls.add (new Control());
        c->slider = std::make_unique<cay::ValueBox>();
        c->get = [&param] { return param.load(); };
        c->set = [&param] (float v) { param.store (v); };
        c->format = std::move (fmt);
        c->mn = mn; c->mx = mx; c->direct = true;
        c->paramPtr = &param;

        auto& s = *c->slider;
        s.setRange (mn, mx, step);
        s.textFromValueFunction = [c] (double v) { return c->format ((float) v); };
        s.valueFromTextFunction = [] (const juce::String& t) { return (double) t.getFloatValue(); };
        s.onValueChange = [c] { c->set ((float) c->slider->getValue()); };
        s.setValue (c->get(), juce::dontSendNotification);
        addAndMakeVisible (s);
        byId[id] = c;
        return *c;
    }

    PlayTab::Control& PlayTab::addIntBox (const juce::String& id, std::atomic<int>& param, int mn, int mx)
    {
        static std::atomic<float> unused;
        auto& c = addBox (id, unused, (float) mn, (float) mx, 1.0,
                          [] (float v) { const int i = juce::roundToInt (v); return (i > 0 ? "+" : "") + juce::String (i); });
        c.paramPtr = &param;
        c.get = [&param] { return (float) param.load(); };
        c.set = [&param] (float v) { param.store (juce::roundToInt (v)); };
        c.slider->setValue (c.get(), juce::dontSendNotification);
        return c;
    }

    cay::Tabs& PlayTab::addToggle (const juce::String& text, std::atomic<bool>& param)
    {
        auto* t = toggles.add (new cay::Tabs ({ text }, false, 12.0f));
        toggleParams.push_back (&param);
        t->isLit = [&param] (int) { return param.load(); };
        t->onClick = [this, &param] (int) { param.store (! param.load()); showPlacements(); };
        addAndMakeVisible (*t);
        return *t;
    }

    void PlayTab::look (const char* id, cay::Mark mark, juce::StringArray scale, cay::Size size, int steps)
    {
        if (auto* k = dynamic_cast<cay::Knob*> (byId[id]->slider.get()))
            k->setLook (mark, size, std::move (scale), steps);
    }

    void PlayTab::place (juce::Component& c, int group, int page, std::function<bool()> when)
    {
        placements.push_back ({ &c, group, page, std::move (when) });
    }

    void PlayTab::place (const char* id, int group, int page, std::function<bool()> when)
    {
        place (*byId[id]->slider, group, page, std::move (when));
    }

    void PlayTab::showPages (int column, int effects)
    {
        columnPage = juce::jlimit (0, 2, column);
        fxPage = juce::jlimit (0, 8, effects);
        showPlacements();
        shownState = -1;
        syncControls();
        backdrop->repaint();
    }

    // Shows what belongs to the pages chosen (and whose condition holds), hides the rest
    void PlayTab::showPlacements()
    {
        for (auto& p : placements)
        {
            const bool onPage = p.group == groupAlways || (p.group == groupColumn ? p.page == columnPage : p.page == fxPage);
            p.c->setVisible (onPage && (p.when == nullptr || p.when()));
        }
    }

    PlayTab::PlayTab (JayProcessor& p)
        : proc (p), linkCanvas (p), filterType (filterNames()), matrix ({ "LFO 1", "LFO 2" }, destinationNames())
    {
        auto& pr = proc.sampler.params;
        using cay::Mark;
        using cay::Size;
        using SE = SamplerEngine;

        backdrop = std::make_unique<PlayTabBackdrop> ([this] (juce::Graphics& g) { paintBackdrop (g); });
        addAndMakeVisible (*backdrop);

        // ---- The top band: the patch ----------------------------------------------------
        loadPatchBtn.onClick = [this]
        {
            choose ("Load Patch", "*.frb", false, [this] (const juce::File& f) { proc.loadBlobAsync (f, 0); });
        };
        savePatchBtn.onClick = [this] { savePatch(); };
        savePatchAsBtn.onClick = [this] { savePatchAs(); };
        exportSfzBtn.onClick = [this]
        {
            auto inst = proc.sampler.getInstrument();
            if (inst == nullptr) return;
            chooser = std::make_unique<juce::FileChooser> ("Export SFZ + WAV", exportFolder().getChildFile (fileSafe (patchName()) + ".sfz"), "*.sfz");
            chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                  | juce::FileBrowserComponent::warnAboutOverwriting,
                [this] (const juce::FileChooser& fc)
                {
                    auto f = fc.getResult();
                    if (f == juce::File()) return;
                    rememberFolder (f);
                    juce::String err;
                    proc.setStatus (proc.exportSfz (f, err) ? "Exported " + f.withFileExtension ("sfz").getFileName() : "Export failed: " + err);
                });
        };
        loadPatchBtn.setTooltip ("Load a patch (.frb): the samples together with every Play tab setting. Other Fanan blobs load too.");
        savePatchBtn.setTooltip ("Save the Play tab settings and the samples into the current patch file");
        savePatchAsBtn.setTooltip ("Save the samples and the Play tab settings as a new patch, under a new name");
        exportSfzBtn.setTooltip ("Write the instrument as an SFZ with a folder of 24-bit WAVs (the effects and the matrix stay in Jay)");
        for (auto* b : { &loadPatchBtn, &savePatchBtn, &savePatchAsBtn, &exportSfzBtn })
            addAndMakeVisible (*b);

        readout.onStep = [this] (int d) { stepPreset (d); };
        readout.onClick = [this] { showPresetMenu(); };
        addAndMakeVisible (readout);

        // ---- The plate's knobs (ranges as in the SFZ Player) ------------------------------------
        addDestination ("ampA", "ATTACK", pr.ampAttack, SE::dAttack, fmtMs);
        add ("ampH", "HOLD", pr.ampHold, 0, 2000, false, fmtMs);
        addDestination ("ampD", "DECAY", pr.ampDecay, SE::dDecay, fmtMs);
        addDestination ("ampS", "SUSTAIN", pr.ampSustain, SE::dSustain, fmtPct);
        addDestination ("ampR", "RELEASE", pr.ampRelease, SE::dRelease, fmtMs);
        addDestination ("ampV", "VELOCITY", pr.ampVeltrack, SE::dVelocity, fmtPct).slider->setTooltip ("Velocity to volume (100 % = full, 0 = every note at full level)");

        addDestination ("cut", "CUTOFF", pr.filterCutoff, SE::dCutoff, fmtHz, Size::large);
        addDestination ("res", "RESONANCE", pr.filterReso, SE::dResonance, fmtPct);
        addDestination ("ktr", "KEY TRACK", pr.filterKeytrack, SE::dKeyTrack, fmtKeytrack).slider->setTooltip ("How far the cutoff follows the keys");

        add ("feA", "ATTACK", pr.filtAttack, 0.1f, 5000, true, fmtMs);
        add ("feH", "HOLD", pr.filtHold, 0, 2000, false, fmtMs);
        add ("feD", "DECAY", pr.filtDecay, 0.1f, 5000, true, fmtMs);
        add ("feS", "SUSTAIN", pr.filtSustain, 0, 1, false, fmtPct);
        add ("feR", "RELEASE", pr.filtRelease, 0.1f, 10000, true, fmtMs);
        addDestination ("feAmt", "AMOUNT", pr.filtEnvAmount, SE::dEnvAmount, fmtSigned).slider->setTooltip ("How far the envelope moves the cutoff, up or down");

        add ("bend", "BEND RANGE", pr.pitchBendRange, 0, 24, false, fmtBend);
        add ("pKt", "KEY TRACK", pr.pitchKeytrack, 0, 200, false, fmtCents).slider->setTooltip ("Pitch keytrack, cents per key (100 = normal)");
        add ("pVt", "VEL TRACK", pr.pitchVeltrack, -100, 100, false, fmtCents).slider->setTooltip ("Pitch by velocity, cents at velocity 127");
        addDestination ("vol", "VOLUME", pr.masterVolume, SE::dVolume, fmtPct, Size::large);

        add ("pA", "ATTACK", pr.pitchAttack, 0, 5000, false, fmtMs);
        add ("pH", "HOLD", pr.pitchHold, 0, 2000, false, fmtMs);
        add ("pD", "DECAY", pr.pitchDecay, 0, 5000, false, fmtMs);
        add ("pS", "SUSTAIN", pr.pitchSustain, 0, 1, false, fmtPct);
        add ("pR", "RELEASE", pr.pitchRelease, 0, 10000, false, fmtMs);
        add ("pDepth", "DEPTH", pr.pitchEnvDepth, -24, 24, false, fmtSemis).slider->setTooltip ("How far the envelope bends the pitch, in semitones");

        // unison and the analog side
        {
            static std::atomic<float> unused;
            auto& c = add ("uniVoices", "VOICES", unused, 1, (float) SE::maxUnison, false, {});
            c.direct = true;
            c.get = [&pr] { return (float) pr.unison.load(); };
            c.set = [&pr] (float v) { pr.unison.store (juce::jlimit (1, SE::maxUnison, juce::roundToInt (v))); };
            c.format = [] (float v) { const int n = juce::roundToInt (v); return n <= 1 ? juce::String ("OFF") : juce::String (n) + " voices"; };
            c.slider->setRange (1, SE::maxUnison, 1);
            c.slider->setValue (c.get(), juce::dontSendNotification);
            c.slider->setTooltip ("Unison: copies of the sample played together, detuned and spread (1 = off). Not with loop sync.");
        }
        add ("uniDetune", "DETUNE", pr.unisonDetune, 0, 100, false, fmtCents).slider->setTooltip ("How far apart the unison's copies are tuned, in cents");
        add ("uniSpread", "SPREAD", pr.unisonSpread, 0, 1, false, fmtPct).slider->setTooltip ("How far the unison's copies spread across the stereo");
        add ("heat", "HEAT", pr.heat, 0, 1, false, fmtPct).slider->setTooltip ("Analog heat: every note drifts a little in pitch and has its own cutoff and level, "
                                                                                "and the output runs warm and saturated through a valve-like stage");
        add ("drive", "DRIVE", pr.drive, 0, 1, false, fmtPct).slider->setTooltip ("Cayman's drive: each voice pushed into a warm clip before the filter");
        add ("sub", "SUB OSC", pr.subLevel, 0, 1, false, fmtPct).slider->setTooltip ("A sine an octave under each note, before the drive and the filter");

        // Bend in whole semitones
        if (auto* b = byId["bend"]) { b->direct = true; b->slider->setRange (0, 24, 1); b->slider->setValue (b->get(), juce::dontSendNotification); }

        // The discs: slate for the main controls, steel for times and rates, amber for levels and amounts
        for (auto* id : { "ampA", "ampH", "ampD", "ampR", "feA", "feH", "feD", "feR", "pA", "pH", "pD", "pR" })
        {
            const juce::String s (id);
            const bool release = s.endsWith ("R"), hold = s.endsWith ("H");
            look (id, Mark::steel, { "0", release ? "10s" : hold ? "2s" : "5s" });
        }
        for (auto* id : { "ampS", "feS", "pS", "ampV" }) look (id, Mark::amber, { "0", "100" });
        look ("cut", Mark::slate, { "20", "", "", "", "20k" }, Size::large);
        look ("res", Mark::amber, { "0", "100" });
        look ("ktr", Mark::slate, { "0", "100" });
        look ("feAmt", Mark::amber, { "-", "0", "+" });
        look ("bend", Mark::slate, { "0", "12", "24" }, Size::small, 24);
        look ("pKt", Mark::slate, { "0", "100", "200" });
        look ("pVt", Mark::amber, { "-100", "0", "+100" });
        look ("vol", Mark::amber, { "0", "", "100", "", "200" }, Size::large);
        look ("pDepth", Mark::amber, { "-24", "0", "+24" });
        look ("uniVoices", Mark::slate, { "1", "", "7" }, Size::small, SE::maxUnison - 1);
        look ("uniDetune", Mark::steel, { "0", "100" });
        look ("uniSpread", Mark::slate, { "0", "100" });
        for (auto* id : { "heat", "drive", "sub" }) look (id, Mark::amber, { "0", "100" });

        // ---- The niche ------------------------------------------------------------------------
        filterType.get = [this] { return proc.sampler.params.filterType.load(); };
        filterType.set = [this] (int i) { proc.sampler.params.filterType.store (i); };
        filterType.setTooltip ("Cayman's filter types: 12 and 24 dB low, high and band passes, notch, peak, shelves, "
                               "a dirty low pass, a ladder, a vowel formant, two combs, a phaser and the acid diode ladder. "
                               "Click for the list, or step with the arrows.");
        addAndMakeVisible (filterType);


        // ---- The column: VOICE, SYNC, MATRIX -------------------------------------------------------
        columnTabs.isLit = [this] (int i) { return i == columnPage; };
        columnTabs.onClick = [this] (int i) { columnPage = i; showPlacements(); backdrop->repaint(); };
        columnTabs.setTooltip ("The voice and what is playing, loop sync, and the matrix that sends the LFOs to the knobs");
        addAndMakeVisible (columnTabs);

        voiceTabs.isLit = [this] (int i) { return (proc.sampler.params.playMode.load() == 1) == (i == 1); };
        voiceTabs.onClick = [this] (int i) { proc.sampler.params.playMode.store (i == 1 ? 1 : 0); };
        addAndMakeVisible (voiceTabs);
        place (voiceTabs, groupColumn, 0);

        monoTabs.isLit = [this] (int i)
        {
            auto& prm = proc.sampler.params;
            const bool hold = prm.monoHoldStolen.load(), nw = prm.monoRetrigNew.load() && ! hold;
            return i == 0 ? hold : i == 1 ? nw : (prm.monoRetrigStolen.load() && ! hold && ! nw);
        };
        monoTabs.onClick = [this] (int i)
        {
            auto& prm = proc.sampler.params;
            prm.monoHoldStolen.store (i == 0);
            prm.monoRetrigNew.store (i == 1);
            prm.monoRetrigStolen.store (i == 2);
        };
        monoTabs.setTooltip ("Mono: when a note is let go and an older one is still held, keep its sound (hold), or start it again");
        addAndMakeVisible (monoTabs);
        place (monoTabs, groupColumn, 0);

        addIntBox ("oct", pr.octaveOffset, -3, 3).slider->setTooltip ("Octave shift. Drag up and down, or double-click to type.");
        {
            // poly voices: picked from a list, dragged, or typed (up to 512)
            auto& c = addIntBox ("poly", pr.polyVoices, 1, 512);
            c.format = [] (float v) { return juce::String (juce::roundToInt (v)); };
            c.slider->setSkewFactorFromMidPoint (64.0);
            if (auto* vb = dynamic_cast<cay::ValueBox*> (c.slider.get()))
                vb->choices = { 1, 2, 4, 6, 8, 12, 16, 24, 32, 48, 64, 96, 128, 192, 256, 384, 512 };
            c.slider->setTooltip ("Poly voices: how many notes can sound at once, up to 512 (the oldest is let go when there are more). "
                                  "Click for the list, or drag up and down.");
        }
        place ("poly", groupColumn, 0);
        {
            // glide: a log range on the glass, typed in milliseconds
            auto& c = add ("porta", "GLIDE", pr.portamentoTime, 1, 2000, true, [] (float v) { return juce::String (juce::roundToInt (v)); });
            removeChildComponent (c.slider.get());
            c.slider = std::make_unique<cay::ValueBox>();
            auto& s = *c.slider;
            auto* cp = &c;
            s.setRange (0.0, 100.0, 0.0);
            s.textFromValueFunction = [cp] (double v) { return cp->format (cp->toParam (v)); };
            s.valueFromTextFunction = [cp] (const juce::String& t) { return cp->fromParam (t.getFloatValue()); };
            s.onValueChange = [cp] { cp->set (cp->toParam (cp->slider->getValue())); };
            s.setValue (c.fromParam (c.get()), juce::dontSendNotification);
            s.setTooltip ("Glide time between notes, in milliseconds (mono)");
            addAndMakeVisible (s);
        }
        place ("oct", groupColumn, 0);
        place ("porta", groupColumn, 0);
        addAndMakeVisible (voicesDisplay);
        addAndMakeVisible (layerDisplay);
        voicesDisplay.setTooltip ("How many voices are sounding");
        layerDisplay.setTooltip ("The BPM layer playing (a patch captured at several tempos)");
        place (voicesDisplay, groupColumn, 0);
        place (layerDisplay, groupColumn, 0);

        syncTabs.isLit = [this] (int i)
        {
            auto& prm = proc.sampler.params;
            return i == 0 ? prm.loopSyncEnabled.load() : prm.loopSyncToHost.load();
        };
        syncTabs.onClick = [this] (int i)
        {
            auto& prm = proc.sampler.params;
            if (i == 0) prm.loopSyncEnabled.store (! prm.loopSyncEnabled.load());
            else        prm.loopSyncToHost.store (! prm.loopSyncToHost.load());
            syncControls();
        };
        syncTabs.setTooltip ("Loop sync: play loops at a new tempo. Host tempo: follow the DAW, else the target below.");
        addAndMakeVisible (syncTabs);
        place (syncTabs, groupColumn, 1);
        addBox ("lsOrig", pr.loopSyncOrigBPM, 30, 300, 0.1, [] (float v) { return juce::String (v, 1); })
            .slider->setTooltip ("The tempo the loops were played at. Drag, or double-click to type.");
        addBox ("lsBars", pr.loopSyncBars, 0.25f, 16, 0.25, [] (float v) { return juce::String (v, 2); })
            .slider->setTooltip ("How many bars a loop lasts");
        addBox ("lsTarget", pr.loopSyncTargetBPM, 30, 300, 0.1, [] (float v) { return juce::String (v, 1); })
            .slider->setTooltip ("The tempo to play the loops at (when not following the host)");
        for (auto* id : { "lsOrig", "lsBars", "lsTarget" }) place (id, groupColumn, 1);

        matrix.getRoutes = [this] (int lfo) { return proc.sampler.params.modLfo[(size_t) (lfo & 1)].routes.load(); };
        matrix.setRoutes = [this] (int lfo, int routes) { proc.sampler.params.modLfo[(size_t) (lfo & 1)].routes.store (routes); };
        matrix.setTooltip ("Pick an LFO on the left, then click the knobs it should play. Its MATRIX AMT knob (on the LFO's page below) sets how far.");
        addAndMakeVisible (matrix);
        place (matrix, groupColumn, 2);

        // ---- The effects band: Cayman's pages ------------------------------------------------------
        fxTabs.isLit = [this] (int i) { return i == fxPage; };
        fxTabs.body = juce::Colour (0xff3b3e44);
        fxTabs.equalWidths = true;
        fxTabs.hasDot = [this] (int i)
        {
            auto& prm = proc.sampler.params;
            return i < 2 ? prm.modLfo[(size_t) i].on.load() : prm.effectOn[(size_t) juce::jlimit (0, SE::Params::numEffects - 1, i - 2)].load();
        };
        fxTabs.onLamp = [this] (int i)
        {
            auto& prm = proc.sampler.params;
            auto& flag = i < 2 ? prm.modLfo[(size_t) i].on : prm.effectOn[(size_t) juce::jlimit (0, SE::Params::numEffects - 1, i - 2)];
            flag.store (! flag.load());
            fxPage = i;         // and its page shows
            showPlacements();
            backdrop->repaint();
        };
        fxTabs.onClick = [this] (int i) { fxPage = i; showPlacements(); backdrop->repaint(); };
        fxTabs.setTooltip ("Cayman's effects, after the voices, and the two LFOs. Click a name for its page, its LED to switch it on or off.");
        addAndMakeVisible (fxTabs);

        // LFO 1 and 2: the wave, the rate free or (SYNC) a note value, how long it takes to fade in,
        // and how far it moves the knobs the matrix sends it to (that is all it moves)
        for (int i = 0; i < 2; ++i)
        {
            auto& l = pr.modLfo[(size_t) i];
            const juce::String n (i + 1);
            addChoice ("l" + n + "Wave", "WAVE", l.wave, SE::lfoWaveNames, SE::numLfoWaves);
            add ("l" + n + "Rate", "RATE", l.rate, 0.05f, 20, true, fmtRate, Size::mini);
            look (("l" + n + "Rate").toRawUTF8(), Mark::steel, { ".05", "", "20" }, Size::mini);
            addChoice ("l" + n + "Note", "NOTE", l.note, SE::noteNames, SE::numNotes);
            auto& sync = addToggle ("SYNC", l.sync);
            sync.setTooltip ("In time with the song: the rate becomes a note value");
            add ("l" + n + "Delay", "DELAY", l.delay, 0, 5000, false, fmtMs, Size::mini).slider->setTooltip (("How long the LFO takes to fade in after a note starts from silence"));
            look (("l" + n + "Delay").toRawUTF8(), Mark::steel, { "0", "", "5s" }, Size::mini);
            add ("l" + n + "Depth", "MATRIX AMT", l.depth, 0, 1, false, fmtPct, Size::mini);
            look (("l" + n + "Depth").toRawUTF8(), Mark::amber, { "0", "", "100" }, Size::mini);
            byId["l" + n + "Depth"]->slider->setTooltip ("How far this LFO moves the knobs the matrix sends it to (at 100 %, half their travel either way)");
            auto* syncFlag = &l.sync;
            place (*byId["l" + n + "Wave"]->slider, groupFx, i);
            place (*byId["l" + n + "Rate"]->slider, groupFx, i, [syncFlag] { return ! syncFlag->load(); });
            place (*byId["l" + n + "Note"]->slider, groupFx, i, [syncFlag] { return syncFlag->load(); });
            place (sync, groupFx, i);
            place (*byId["l" + n + "Delay"]->slider, groupFx, i);
            place (*byId["l" + n + "Depth"]->slider, groupFx, i);
        }

        add ("vibRate", "RATE", pr.vibRate, 0.5f, 12, true, fmtRate, Size::mini);
        add ("tremolo", "TREMOLO", pr.tremolo, 0, 1, false, fmtPct, Size::mini);
        add ("vibrato", "VIBRATO", pr.vibrato, 0, 100, false, fmtCents, Size::mini).slider->setTooltip ("Vibrato in cents; the mod wheel adds up to 50 more");
        look ("vibRate", Mark::steel, { ".5", "", "12" }, Size::mini);
        look ("tremolo", Mark::amber, { "0", "", "100" }, Size::mini);
        look ("vibrato", Mark::amber, { "0", "", "100" }, Size::mini);
        for (auto* id : { "vibRate", "tremolo", "vibrato" }) place (id, groupFx, fxVibration);

        add ("chRate", "RATE", pr.chorusRate, 0, 1, false, fmtPct, Size::mini);
        add ("chDepth", "DEPTH", pr.chorusDepth, 0, 1, false, fmtPct, Size::mini);
        addDestination ("chMix", "MIX", pr.chorusMix, SE::dChorusMix, fmtPct, Size::mini);
        look ("chRate", Mark::steel, { "0", "", "100" }, Size::mini);
        for (auto* id : { "chDepth", "chMix" }) look (id, Mark::amber, { "0", "", "100" }, Size::mini);
        add ("chVoices", "VOICES", pr.chorusVoices, 2, 8, false, [] (float v) { return juce::String (juce::roundToInt (v)) + " voices"; }, Size::mini)
            .slider->setTooltip ("SUPER: how many detuned copies (2 to 8)");
        add ("chSpread", "SPREAD", pr.chorusSpread, 0, 1, false, fmtPct, Size::mini).slider->setTooltip ("SUPER: how wide the copies spread across the stereo");
        look ("chVoices", Mark::steel, { "2", "", "8" }, Size::mini);
        look ("chSpread", Mark::amber, { "0", "", "100" }, Size::mini);
        for (auto* id : { "chRate", "chDepth", "chMix" }) place (id, groupFx, fxChorus);
        for (auto* id : { "chVoices", "chSpread" }) place (id, groupFx, fxChorus, [this] { return proc.sampler.params.chorusMode.load() == 1; });
        chorusMode.isLit = [this] (int i) { return proc.sampler.params.chorusMode.load() == i; };
        chorusMode.onClick = [this] (int i) { proc.sampler.params.chorusMode.store (i); };
        chorusMode.setTooltip ("CLASSIC: a Juno-style chorus. SUPER: a supersaw - the sound held in several copies a few cents apart, "
                               "beating against each other, spread across the stereo.");
        addAndMakeVisible (chorusMode);
        place (chorusMode, groupFx, fxChorus);

        add ("phRate", "RATE", pr.phaserRate, 0.05f, 4, true, fmtRate, Size::mini);
        add ("phDepth", "DEPTH", pr.phaserDepth, 0, 1, false, fmtPct, Size::mini);
        add ("phFb", "FEEDBACK", pr.phaserFeedback, 0, 0.9f, false, fmtPct, Size::mini);
        addDestination ("phMix", "MIX", pr.phaserMix, SE::dPhaserMix, fmtPct, Size::mini);
        look ("phRate", Mark::steel, { ".05", "", "4" }, Size::mini);
        look ("phFb", Mark::amber, { "0", "", "90" }, Size::mini);
        for (auto* id : { "phDepth", "phMix" }) look (id, Mark::amber, { "0", "", "100" }, Size::mini);
        for (auto* id : { "phRate", "phDepth", "phFb", "phMix" }) place (id, groupFx, fxPhaser);

        add ("wahSens", "SENS", pr.wahSens, 0, 1, false, fmtPct, Size::mini).slider->setTooltip ("How far the sound's own level opens the wah");
        add ("wahRate", "RATE", pr.wahRate, 0.05f, 8, true, fmtRate, Size::mini);
        add ("wahDepth", "DEPTH", pr.wahDepth, 0, 1, false, fmtPct, Size::mini);
        addDestination ("wahFreq", "FREQ", pr.wahFreq, SE::dWahFreq, fmtHz, Size::mini);
        add ("wahQ", "Q", pr.wahQ, 0, 1, false, fmtPct, Size::mini);
        add ("wahMix", "MIX", pr.wahMix, 0, 1, false, fmtPct, Size::mini);
        look ("wahRate", Mark::steel, { ".05", "", "8" }, Size::mini);
        look ("wahFreq", Mark::slate, { "80", "", "1.5k" }, Size::mini);
        look ("wahQ", Mark::slate, { "0", "", "100" }, Size::mini);
        for (auto* id : { "wahSens", "wahDepth", "wahMix" }) look (id, Mark::amber, { "0", "", "100" }, Size::mini);
        for (auto* id : { "wahSens", "wahRate", "wahDepth", "wahFreq", "wahQ", "wahMix" }) place (id, groupFx, fxWah);

        vowelLane.getColumn = [this] (int i) { return proc.sampler.params.vowelColumns[(size_t) (i & 7)].load(); };
        vowelLane.setColumn = [this] (int i, int v) { proc.sampler.params.vowelColumns[(size_t) (i & 7)].store (v); };
        vowelLane.getSteps = [this] { return proc.sampler.params.gateSteps.load(); };
        vowelLane.setSteps = [this] (int s) { proc.sampler.params.gateSteps.store (s & 0xffff); };
        vowelLane.getMarker = [this] { return proc.sampler.vowelMarker(); };
        vowelLane.setTooltip ("Eight columns, a vowel each: drag the dots. The marker steps across them in time with the song. "
                              "Under them, the gate's 16 steps: click one to close it.");
        addAndMakeVisible (vowelLane);
        place (vowelLane, groupFx, fxVowel);
        addChoice ("vowNote", "RATE", pr.vowelNote, SE::noteNames, SE::numNotes).slider->setTooltip ("How long the marker stays in a column");
        place ("vowNote", groupFx, fxVowel);
        vowelMode.isLit = [this] (int i) { return proc.sampler.params.vowelJump.load() == (i == 1); };
        vowelMode.onClick = [this] (int i) { proc.sampler.params.vowelJump.store (i == 1); };
        vowelMode.setTooltip ("Morph glides from vowel to vowel across a column; jump changes as the marker enters one");
        addAndMakeVisible (vowelMode);
        place (vowelMode, groupFx, fxVowel);
        vowelDir.isLit = [this] (int i) { return proc.sampler.params.vowelUpDown.load() == (i == 1); };
        vowelDir.onClick = [this] (int i) { proc.sampler.params.vowelUpDown.store (i == 1); };
        vowelDir.setTooltip ("Up runs the columns 1 to 8 over and over; up-down runs 1 to 8 and back down. The gate's steps follow.");
        addAndMakeVisible (vowelDir);
        place (vowelDir, groupFx, fxVowel);
        add ("vowRes", "RES", pr.vowelRes, 0, 1, false, fmtPct, Size::mini);
        add ("vowMix", "MIX", pr.vowelMix, 0, 1, false, fmtPct, Size::mini);
        add ("vowGate", "GATE", pr.vowelGate, 0, 1, false, fmtPct, Size::mini).slider->setTooltip ("How far a closed step turns the sound down");
        look ("vowRes", Mark::slate, { "0", "", "100" }, Size::mini);
        for (auto* id : { "vowMix", "vowGate" }) look (id, Mark::amber, { "0", "", "100" }, Size::mini);
        for (auto* id : { "vowRes", "vowMix", "vowGate" }) place (id, groupFx, fxVowel);

        add ("dlTime", "TIME", pr.delayTime, 10, 2400, true, fmtMs, Size::mini);
        look ("dlTime", Mark::steel, { "10", "", "2.4k" }, Size::mini);
        addChoice ("dlNote", "NOTE", pr.delayNote, SE::delayNoteNames, SE::numNotes);
        auto& delaySync = addToggle ("SYNC", pr.delaySync);
        delaySync.setTooltip ("In time with the song: the time becomes a note value");
        add ("dlFb", "FEEDBACK", pr.delayFeedback, 0, 0.95f, false, fmtPct, Size::mini);
        add ("dlTone", "TONE", pr.delayTone, 500, 20000, true, fmtHz, Size::mini).slider->setTooltip ("How dark the echoes get");
        addDestination ("dlMix", "MIX", pr.delayMix, SE::dDelayMix, fmtPct, Size::mini);
        look ("dlFb", Mark::amber, { "0", "", "95" }, Size::mini);
        look ("dlTone", Mark::slate, { "500", "", "20k" }, Size::mini);
        look ("dlMix", Mark::amber, { "0", "", "100" }, Size::mini);
        place ("dlTime", groupFx, fxDelay, [this] { return ! proc.sampler.params.delaySync.load(); });
        place ("dlNote", groupFx, fxDelay, [this] { return proc.sampler.params.delaySync.load(); });
        place (delaySync, groupFx, fxDelay);
        for (auto* id : { "dlFb", "dlTone", "dlMix" }) place (id, groupFx, fxDelay);

        add ("rvSize", "SIZE", pr.reverbSize, 0, 1, false, fmtPct, Size::mini);
        add ("rvDamp", "DAMP", pr.reverbDamp, 0, 1, false, fmtPct, Size::mini);
        add ("rvPre", "PRE", pr.reverbPre, 0, 200, false, fmtMs, Size::mini).slider->setTooltip ("The pre-delay before the reverb starts");
        add ("rvDry", "DRY", pr.reverbDry, 0, 1, false, fmtPct, Size::mini).slider->setTooltip ("The dry sound's level (100 % = untouched)");
        addDestination ("rvMix", "WET", pr.reverbMix, SE::dReverbMix, fmtPct, Size::mini);
        look ("rvSize", Mark::slate, { "0", "", "100" }, Size::mini);
        look ("rvDamp", Mark::slate, { "0", "", "100" }, Size::mini);
        look ("rvPre", Mark::steel, { "0", "", "200" }, Size::mini);
        look ("rvDry", Mark::amber, { "0", "", "100" }, Size::mini);
        look ("rvMix", Mark::amber, { "0", "", "100" }, Size::mini);
        for (auto* id : { "rvSize", "rvDamp", "rvPre", "rvDry", "rvMix" }) place (id, groupFx, fxReverb);
        reverbAlgo.isLit = [this] (int i) { return proc.sampler.params.reverbAlgo.load() == i; };
        reverbAlgo.onClick = [this] (int i) { proc.sampler.params.reverbAlgo.store (i); };
        reverbAlgo.setTooltip ("Grex's reverb: a hall (a small room at low size, a big hall at high) or a bright, dense plate");
        addAndMakeVisible (reverbAlgo);
        place (reverbAlgo, groupFx, fxReverb);

        if (lastFolderFile().existsAsFile())
        {
            juce::File f (lastFolderFile().loadFileAsString().trim());
            if (f.isDirectory()) lastFolder = f;
        }

        addAndMakeVisible (linkCanvas);
        setupLinks();
        showPlacements();
        syncControls();
        refreshFromProcessor();
        startTimerHz (30);
    }

    PlayTab::~PlayTab() = default;

    // ---- MIDI LINK -------------------------------------------------------------------------------
    namespace
    {
        // "filterCutoff" -> "Filter Cutoff", "lfo1Rate" -> "LFO 1 Rate", "effectOn3" -> "Phaser On"
        juce::String linkLabel (const juce::String& name)
        {
            static const char* const fx[] { "Vibration", "Chorus", "Phaser", "Wah", "Vowel", "Delay", "Reverb" };
            if (name.startsWith ("effectOn"))
                return juce::String (fx[juce::jlimit (0, 6, name.substring (8).getIntValue())]) + " On";
            juce::String out;
            for (int i = 0; i < name.length(); ++i)
            {
                const auto c = name[i];
                const bool cap = juce::CharacterFunctions::isUpperCase (c), digit = juce::CharacterFunctions::isDigit (c);
                if (i > 0 && (cap || (digit && ! juce::CharacterFunctions::isDigit (name[i - 1])))) out << ' ';
                out << (i == 0 ? juce::CharacterFunctions::toUpperCase (c) : c);
            }
            return out.replace ("Lfo", "LFO").replace ("Bpm", "BPM").replace ("Filt ", "Filter Env ").replace ("Reverb Mix", "Reverb Wet")
                      .replace ("Veltrack", "Vel Track").replace ("Keytrack", "Key Track");
        }
    }

    void PlayTab::setupLinks()
    {
        using SE = SamplerEngine;
        auto targetFor = [this] (void* ptr, float mn, float mx, bool log, int places)
        {
            link::Target t;
            t.name = proc.nameOfParam (ptr);
            t.label = linkLabel (t.name);
            t.mn = mn; t.mx = mx; t.log = log; t.places = places;
            return t;
        };

        // the knobs and the values on the glass
        for (auto* c : controls)
        {
            if (c->paramPtr == nullptr) continue;
            link::Target t;
            if (c->direct)
            {
                const auto range = c->slider->getRange();
                const double step = c->slider->getInterval();
                t = targetFor (c->paramPtr, (float) range.getStart(), (float) range.getEnd(), false,
                               step >= 1.0 ? juce::jmin (128, (int) std::lround (range.getLength() / step) + 1) : 0);
            }
            else
                t = targetFor (c->paramPtr, c->mn, c->mx, c->log, 0);
            if (t.valid()) ui::linkTarget (*c->slider, proc, t);
        }

        // the SYNC switches
        for (int i = 0; i < toggles.size() && i < (int) toggleParams.size(); ++i)
            if (auto t = targetFor (toggleParams[(size_t) i], 0.0f, 1.0f, false, 2); t.valid())
                ui::linkTarget (*toggles[i], proc, t);

        // the two-way switches
        auto& pr = proc.sampler.params;
        for (auto [tabs, ptr] : { std::pair<cay::Tabs*, void*> { &voiceTabs, &pr.playMode }, { &vowelMode, &pr.vowelJump },
                                  { &vowelDir, &pr.vowelUpDown }, { &chorusMode, &pr.chorusMode }, { &reverbAlgo, &pr.reverbAlgo } })
            if (auto t = targetFor (ptr, 0.0f, 1.0f, false, 2); t.valid())
                ui::linkTarget (*tabs, proc, t);

        // the filter type: its 17 places
        if (auto t = targetFor (&pr.filterType, 0.0f, (float) (SE::Params::numFilterTypes - 1), false, SE::Params::numFilterTypes); t.valid())
            ui::linkTarget (filterType, proc, t);

        // rows of switches, each its own: the effects' LEDs (and the LFOs' on), the mono modes, Loop Sync
        auto rowOf = [this, targetFor] (cay::Tabs& tabs, std::function<void* (int)> ptrOf)
        {
            ui::linkTarget (tabs, proc, [&tabs, ptrOf, targetFor] (juce::Point<int> p)
            {
                const int i = tabs.itemAt (p);
                return i < 0 ? link::Target() : targetFor (ptrOf (i), 0.0f, 1.0f, false, 2);
            });
        };
        rowOf (fxTabs, [&pr] (int i) -> void*
        {
            return i < 2 ? (void*) &pr.modLfo[(size_t) i].on : (void*) &pr.effectOn[(size_t) juce::jlimit (0, SE::Params::numEffects - 1, i - 2)];
        });
        rowOf (monoTabs, [&pr] (int i) -> void* { return i == 0 ? (void*) &pr.monoHoldStolen : i == 1 ? (void*) &pr.monoRetrigNew : (void*) &pr.monoRetrigStolen; });
        rowOf (syncTabs, [&pr] (int i) -> void* { return i == 0 ? (void*) &pr.loopSyncEnabled : (void*) &pr.loopSyncToHost; });
    }

    // =========================================================================
    juce::File PlayTab::exportFolder() const
    {
        if (lastFolder.isDirectory()) return lastFolder;
        return samplesFolder();
    }

    void PlayTab::rememberFolder (const juce::File& f)
    {
        lastFolder = f.getParentDirectory();
        lastFolderFile().getParentDirectory().createDirectory();
        lastFolderFile().replaceWithText (lastFolder.getFullPathName());
    }

    void PlayTab::choose (const juce::String& title, const juce::String& pattern, bool save, std::function<void (const juce::File&)> fn)
    {
        chooser = std::make_unique<juce::FileChooser> (title, exportFolder(), pattern);
        auto chooserFlags = (save ? juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting
                           : juce::FileBrowserComponent::openMode) | juce::FileBrowserComponent::canSelectFiles;
        chooser->launchAsync (chooserFlags, [this, fn] (const juce::FileChooser& fc)
        {
            auto f = fc.getResult();
            if (f == juce::File()) return;
            rememberFolder (f);
            fn (f);
        });
    }

    // ---- Patches -----------------------------------------------------------------------
    juce::String PlayTab::patchName() const
    {
        if (proc.patchFile != juce::File()) return proc.patchFile.getFileNameWithoutExtension();
        auto inst = proc.sampler.getInstrument();
        return inst != nullptr ? inst->name : juce::String();
    }

    void PlayTab::savePatch()
    {
        if (proc.sampler.getInstrument() == nullptr) return;
        if (proc.patchFile == juce::File()) { savePatchAs(); return; }
        juce::String err;
        const auto f = proc.patchFile;
        proc.setStatus (proc.savePatch (f, err) ? "Saved " + f.getFileName() : "Save failed: " + err);
        refreshFromProcessor();
    }

    void PlayTab::savePatchAs()
    {
        if (proc.sampler.getInstrument() == nullptr) return;
        const auto folder = proc.patchFile != juce::File() ? proc.patchFile.getParentDirectory() : exportFolder();
        chooser = std::make_unique<juce::FileChooser> ("Save Patch As", folder.getChildFile (fileSafe (patchName()) + ".frb"), "*.frb");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                  | juce::FileBrowserComponent::warnAboutOverwriting,
            [this] (const juce::FileChooser& fc)
            {
                auto f = fc.getResult();
                if (f == juce::File()) return;
                f = f.withFileExtension ("frb");
                rememberFolder (f);
                juce::String err;
                proc.setStatus (proc.savePatch (f, err) ? "Saved " + f.getFileName() : "Save failed: " + err);
                refreshFromProcessor();
            });
    }

    // A file of several presets (a blob from elsewhere): the arrows and the menu pick one
    void PlayTab::stepPreset (int delta)
    {
        auto inst = proc.sampler.getInstrument();
        if (inst == nullptr || inst->source != Instrument::Source::blob || inst->blobPresets.size() < 2 || proc.isLoading()) return;
        const int n = inst->blobPresets.size();
        proc.loadBlobAsync (inst->file, ((inst->blobPreset + delta) % n + n) % n);
    }

    void PlayTab::showPresetMenu()
    {
        auto inst = proc.sampler.getInstrument();
        if (inst == nullptr || inst->source != Instrument::Source::blob || inst->blobPresets.size() < 2) return;
        juce::PopupMenu menu;
        for (int i = 0; i < inst->blobPresets.size(); ++i)
            menu.addItem (i + 1, inst->blobPresets[i], true, i == inst->blobPreset);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (readout).withMinimumWidth (readout.getWidth()),
            [this, file = inst->file] (int r)
            {
                auto now = proc.sampler.getInstrument();
                if (r > 0 && now != nullptr && now->file == file && r - 1 != now->blobPreset)
                    proc.loadBlobAsync (file, r - 1);
            });
    }


    // =========================================================================
    void PlayTab::refreshFromProcessor()
    {
        auto inst = proc.sampler.getInstrument();
        for (auto* b : { &savePatchBtn, &savePatchAsBtn, &exportSfzBtn }) b->setEnabled (inst != nullptr);
        savePatchBtn.setTooltip (proc.patchFile != juce::File() ? "Save the Play tab settings and the samples into " + proc.patchFile.getFileName()
                                                                : juce::String ("Not saved as a patch yet - asks for a name"));
        updateReadouts();
        syncControls();
    }

    // Everything the tabs, the lamps and the pages' contents depend on, in one number
    juce::int64 PlayTab::tabsState() const
    {
        auto& pr = proc.sampler.params;
        juce::int64 s = pr.filterType.load() & 31;
        int bit = 5;
        auto flag = [&s, &bit] (bool b) { s |= (juce::int64) (b ? 1 : 0) << bit++; };
        flag (pr.playMode.load() == 1);
        flag (pr.monoHoldStolen.load());
        flag (pr.monoRetrigNew.load());
        flag (pr.monoRetrigStolen.load());
        flag (pr.loopSyncEnabled.load());
        flag (pr.loopSyncToHost.load());
        for (int i = 0; i < 9; ++i) flag (fxTabs.hasDot (i));
        flag (pr.modLfo[0].sync.load());
        flag (pr.modLfo[1].sync.load());
        flag (pr.delaySync.load());
        flag (pr.vowelJump.load());
        flag (pr.vowelUpDown.load());
        flag (pr.reverbAlgo.load() == 1);
        flag (pr.chorusMode.load() == 1);
        return s;
    }

    void PlayTab::syncControls()
    {
        // Follow the params (changed by a capture, a patch load, the project)
        for (auto* c : controls)
        {
            if (c->slider->isMouseButtonDown()) continue;
            const double want = c->fromParam (c->get());
            if (std::abs (want - c->slider->getValue()) > (c->direct ? 0.001 : 0.05))
                c->slider->setValue (want, juce::dontSendNotification);
        }
        filterType.refresh();
        matrix.refresh();
        vowelLane.refresh();

        auto& pr = proc.sampler.params;
        if (const auto s = tabsState(); s != shownState)
        {
            shownState = s;
            const bool mono = pr.playMode.load() == 1;
            monoTabs.setEnabled (mono);
            byId["poly"]->slider->setEnabled (! mono);
            byId["porta"]->slider->setEnabled (mono);
            byId["lsTarget"]->slider->setEnabled (! pr.loopSyncToHost.load());
            if (auto* k = dynamic_cast<cay::Knob*> (byId["chDepth"]->slider.get()))     // SUPER: the depth is the detune
                k->setCaption (pr.chorusMode.load() == 1 ? "DETUNE" : "DEPTH");
            byId["chDepth"]->slider->setTooltip (pr.chorusMode.load() == 1 ? "How far apart the copies are tuned (3 to 40 cents)"
                                                                             : "How far the chorus sweeps");
            byId["chRate"]->slider->setTooltip (pr.chorusMode.load() == 1 ? "How fast the copies drift (a slow breathing)"
                                                                            : "How fast the chorus sweeps");
            for (auto* t : { &columnTabs, &voiceTabs, &monoTabs, &syncTabs, &fxTabs, &vowelMode, &vowelDir, &chorusMode, &reverbAlgo }) t->repaint();
            for (auto* t : toggles) t->repaint();
            showPlacements();
        }
    }

    void PlayTab::timerCallback()
    {
        if (! isShowing()) return;
        syncControls();
        // the knobs the matrix moves (the vowel lane follows in syncControls)
        for (auto* c : controls)
            if (auto* k = dynamic_cast<cay::Knob*> (c->slider.get()); k != nullptr && k->modulation != nullptr && k->isVisible())
                k->refreshModulation();
        if (++tick % 3 == 0) updateReadouts();
    }

    // The patch readout and the PLAYING windows (also before the tab is first shown)
    void PlayTab::updateReadouts()
    {
        auto inst = proc.sampler.getInstrument();
        juce::String info;
        if (proc.isLoading()) info = "Loading...";
        else if (inst == nullptr) info = "Capture one in the Capture tab, or load a patch";
        else info = inst->describe();
        const bool several = inst != nullptr && inst->source == Instrument::Source::blob && inst->blobPresets.size() > 1;
        auto name = inst == nullptr ? juce::String() : several ? inst->blobPresets[inst->blobPreset] : patchName();
        readout.setText (name, info, several);

        voicesDisplay.setText (juce::String (proc.sampler.activeVoiceCount()));
        const int layer = proc.sampler.playingBpmLayer();
        layerDisplay.setText (layer > 0 ? juce::String (layer) : juce::String ("-"));
    }

    // =========================================================================
    void PlayTab::paint (juce::Graphics&) {}

    void PlayTab::paintBackdrop (juce::Graphics& g)
    {
        g.fillAll (cay::tok::rack);
        const auto plate = getLocalBounds().toFloat().reduced (3.0f);
        cay::drawPlate (g, plate);

        for (const auto& s : sections)
            cay::drawSection (g, s.r.toFloat(), s.title, plate.getHeight());

        cay::drawGlass (g, glass);
        for (const auto& n : niches)
        {
            juce::Path p;
            p.addRoundedRectangle (n, 8.0f);
            cay::drawGlass (g, p);
        }
        auto showing = [this] (int group, int page)
        {
            return group == groupAlways || page == (group == groupColumn ? columnPage : fxPage);
        };
        g.setColour (cay::tok::yellow.withAlpha (0.25f));
        for (const auto& r : glassRules)
            if (showing (r.group, r.page)) g.drawLine (r.line, 1.0f);
        for (const auto& c : glassCaptions)
            if (showing (c.group, c.page)) cay::glassText (g, c.text, c.r.toFloat());
    }

    void PlayTab::resized()
    {
        backdrop->setBounds (getLocalBounds());
        sections.clear();
        niches.clear();
        glassCaptions.clear();
        glassRules.clear();

        const int W = getWidth(), H = getHeight();
        constexpr int m = 24, colW = 290;
        const int bandTop = 10, bandBottom = 56;           // the top band
        const int fxTop = H - 142, fxBottom = H - 10;      // the effects band
        const int xc = W - m - colW;                       // the column's left edge

        // ---- The glass: a band across the top, a column down the right, a band along the bottom ----
        {
            const float x0 = m, y0 = (float) bandTop, x1 = (float) (W - m), y3 = (float) fxBottom,
                        yb = (float) bandBottom, yt = (float) fxTop, xi = (float) xc, r = 10.0f, R = 16.0f;
            glass.clear();
            glass.startNewSubPath (x0 + r, y0);
            glass.lineTo (x1 - r, y0);  glass.quadraticTo (x1, y0, x1, y0 + r);
            glass.lineTo (x1, y3 - r);  glass.quadraticTo (x1, y3, x1 - r, y3);
            glass.lineTo (x0 + r, y3);  glass.quadraticTo (x0, y3, x0, y3 - r);
            glass.lineTo (x0, yt + r);  glass.quadraticTo (x0, yt, x0 + r, yt);
            glass.lineTo (xi - R, yt);  glass.quadraticTo (xi, yt, xi, yt - R);    // the inside corners, curved
            glass.lineTo (xi, yb + R);  glass.quadraticTo (xi, yb, xi - R, yb);
            glass.lineTo (x0 + r, yb);  glass.quadraticTo (x0, yb, x0, yb - r);
            glass.lineTo (x0, y0 + r);  glass.quadraticTo (x0, y0, x0 + r, y0);
            glass.closeSubPath();
        }

        auto caption = [this] (juce::Rectangle<int> r, const juce::String& text, int group = groupAlways, int page = 0)
        {
            glassCaptions.push_back ({ r, text, group, page });
        };

        // a knob by its centre: its bounds come from its size
        auto putKnob = [] (juce::Component& c, int x, int cy, int w)
        {
            if (auto* k = dynamic_cast<cay::Knob*> (&c))
            {
                const auto km = cay::Knob::metrics (k->getSize());
                k->setBounds (x, cy - km.centreY, w, km.height);
            }
            else
                c.setBounds (x, cy - 18, w, 36);
        };

        // ---- The top band: load / save / save as, the readout, export --------------------------
        {
            const int bh = 30, by = bandTop + (bandBottom - bandTop - bh) / 2;
            int x = m + 12;
            for (auto [b, w] : { std::pair<juce::Button*, int> { &loadPatchBtn, 116 }, { &savePatchBtn, 74 }, { &savePatchAsBtn, 90 } })
            {
                b->setBounds (x, by, w, bh);
                x += w + 8;
            }
            exportSfzBtn.setBounds (W - m - 12 - 116, by, 116, bh);
            linkCanvas.setBounds (exportSfzBtn.getX() - 12 - 214, bandTop + 6, 214, bandBottom - bandTop - 12);
            const int left = x + 16, right = linkCanvas.getX() - 16;
            const int rw = juce::jmin (620, right - left);
            const int rx = juce::jlimit (left, right - rw, W / 2 - rw / 2);
            readout.setBounds (rx, bandTop + 4, rw, bandBottom - bandTop - 8);
        }

        // ---- The plate: three rows of sections ----------------------------------------------
        const int px0 = m, px1 = xc - 14, py0 = bandBottom + 12, py1 = fxTop - 12;
        constexpr int gap = 12, slot = 78, leftW = 6 * slot + 24;
        const int rowH = (py1 - py0 - 2 * gap) / 3;

        // places items (knob ids, or nullptr and a width for a niche) evenly across a section; returns the niches
        auto spread = [this, rowH, &putKnob] (juce::Rectangle<int> sec, std::vector<std::pair<const char*, int>> items)
        {
            const int cy = sec.getY() + 58;
            int total = 0;
            for (auto& it : items) total += it.second;
            const auto inner = sec.reduced (12, 0);
            const float spare = (float) (inner.getWidth() - total) / (float) (items.size() + 1);
            float x = (float) inner.getX() + spare;
            std::vector<juce::Rectangle<float>> found;
            for (auto& [id, w] : items)
            {
                const int ix = juce::roundToInt (x);
                if (id == nullptr)
                    found.push_back (juce::Rectangle<float> ((float) ix, (float) sec.getY() + 16.0f, (float) w, (float) rowH - 26.0f));
                else
                    putKnob (*byId[id]->slider, ix, cy, w);
                x += (float) w + spare;
            }
            return found;
        };
        auto section = [this] (int x, int y, int w, int h, const char* title)
        {
            sections.push_back ({ { x, y, w, h }, title });
            return juce::Rectangle<int> (x, y, w, h);
        };

        const int rightX = px0 + leftW + 14;
        // row 1: the amp envelope, the filter (its type in a niche)
        int y = py0;
        spread (section (px0, y, leftW, rowH, "AMP ENVELOPE"), { { "ampA", slot }, { "ampH", slot }, { "ampD", slot }, { "ampS", slot }, { "ampR", slot }, { "ampV", slot } });
        {
            auto n = spread (section (rightX, y, px1 - rightX, rowH, "FILTER"), { { nullptr, 150 }, { "cut", 108 }, { "res", 88 }, { "ktr", 88 } });
            niches.push_back (n[0]);
            const auto nr = n[0].toNearestInt();
            const int top = nr.getY() + (nr.getHeight() - 54) / 2;
            caption ({ nr.getX(), top, nr.getWidth(), 16 }, "TYPE");
            filterType.setBounds (nr.getX() + 10, top + 22, nr.getWidth() - 20, 32);
        }

        // row 2: the filter envelope, pitch, output
        y += rowH + gap;
        spread (section (px0, y, leftW, rowH, "FILTER ENVELOPE"), { { "feA", slot }, { "feH", slot }, { "feD", slot }, { "feS", slot }, { "feR", slot }, { "feAmt", slot } });
        constexpr int pitchW = 3 * 84 + 24;
        spread (section (rightX, y, pitchW, rowH, "PITCH"), { { "bend", 84 }, { "pKt", 84 }, { "pVt", 84 } });
        spread (section (rightX + pitchW + 14, y, px1 - (rightX + pitchW + 14), rowH, "OUTPUT"), { { "vol", 110 } });

        // row 3: the pitch envelope, unison, the analog side
        y += rowH + gap;
        spread (section (px0, y, leftW, rowH, "PITCH ENVELOPE"), { { "pA", slot }, { "pH", slot }, { "pD", slot }, { "pS", slot }, { "pR", slot }, { "pDepth", slot } });
        {
            constexpr int uniW = 3 * 70 + 24;
            spread (section (rightX, y, uniW, rowH, "UNISON"), { { "uniVoices", 70 }, { "uniDetune", 70 }, { "uniSpread", 70 } });
            spread (section (rightX + uniW + 14, y, px1 - (rightX + uniW + 14), rowH, "ANALOG"), { { "heat", 70 }, { "drive", 70 }, { "sub", 70 } });
        }

        // ---- The column: VOICE, SYNC, MATRIX on tabs ---------------------------------------------
        {
            const int cx = xc + 16, cw = colW - 32;
            columnTabs.setBounds (cx, bandBottom + 12, cw, 28);
            const int ct = bandBottom + 52;

            auto boxes = [this, cx, cw, &caption] (int yy, int page, std::vector<std::pair<const char*, const char*>> items)
            {
                const int n = (int) items.size(), bgap = 14, bw = (cw - bgap * (n - 1)) / n;
                for (int i = 0; i < n; ++i)
                {
                    const int bx = cx + i * (bw + bgap);
                    byId[items[(size_t) i].first]->slider->setBounds (bx, yy, bw, 36);
                    caption ({ bx - 6, yy + 40, bw + 12, 16 }, items[(size_t) i].second, groupColumn, page);
                }
            };

            // VOICE
            voiceTabs.setBounds (cx, ct, cw, 28);
            monoTabs.setBounds (cx, ct + 36, cw, 84);
            boxes (ct + 132, 0, { { "oct", "OCTAVE" }, { "porta", "GLIDE MS" }, { "poly", "POLY VOICES" } });
            glassRules.push_back ({ { (float) cx, (float) (ct + 200), (float) (cx + cw), (float) (ct + 200) }, groupColumn, 0 });
            caption ({ cx, ct + 210, cw, 16 }, "PLAYING", groupColumn, 0);
            const int bw = (cw - 14) / 2;
            voicesDisplay.setBounds (cx, ct + 232, bw, 36);
            layerDisplay.setBounds (cx + bw + 14, ct + 232, bw, 36);
            caption ({ cx - 6, ct + 272, bw + 12, 16 }, "VOICES", groupColumn, 0);
            caption ({ cx + bw + 8, ct + 272, bw + 12, 16 }, "BPM LAYER", groupColumn, 0);

            // SYNC
            syncTabs.setBounds (cx, ct, cw, 28);
            boxes (ct + 44, 1, { { "lsOrig", "LOOP BPM" }, { "lsBars", "BARS" }, { "lsTarget", "TARGET BPM" } });

            // MATRIX
            matrix.setBounds (cx, ct, cw, fxTop - 10 - ct);
        }

        // ---- The effects band: the pages' tabs, then the page -----------------------------------
        {
            const int bx = m + 14, bw = W - 2 * m - 28;
            fxTabs.setBounds (bx, fxTop + 10, bw, 26);
            const int cy = fxTop + 44 + 32;      // the mini knobs' centres

            // a page's controls side by side, centred in the band: a knob (height 0) by its centre, the rest by height
            struct Item { juce::Component* c; int w, h; };
            auto row = [&] (std::vector<Item> items)
            {
                constexpr int itemGap = 12;
                int total = itemGap * ((int) items.size() - 1);
                for (auto& it : items) total += it.w;
                int x = bx + (bw - total) / 2;
                for (auto& it : items)
                {
                    if (it.c == nullptr) {}     // room kept (for a caption)
                    else if (it.h == 0) putKnob (*it.c, x, cy, it.w);
                    else           it.c->setBounds (x, cy - it.h / 2 - 4, it.w, it.h);
                    x += it.w + itemGap;
                }
            };
            auto knob = [this] (const char* id) { return Item { byId[id]->slider.get(), 84, 0 }; };
            constexpr int toggleW = 64, toggleH = 26;

            for (int i = 0; i < 2; ++i)
            {
                const juce::String n (i + 1);
                auto id = [&n] (const char* what) { return ("l" + n + what); };
                row ({ { byId[id ("Wave")]->slider.get(), 96, 0 }, { byId[id ("Rate")]->slider.get(), 84, 0 }, { toggles[i], toggleW, toggleH },
                       { byId[id ("Delay")]->slider.get(), 84, 0 },
                       { byId[id ("Depth")]->slider.get(), 90, 0 }, { nullptr, 290, 0 } });
                byId[id ("Note")]->slider->setBounds (byId[id ("Rate")]->slider->getBounds());
                const auto depth = byId[id ("Depth")]->slider->getBounds();
                caption ({ depth.getRight() + 16, cy - 8, 290, 16 }, "SEND IT TO KNOBS ON THE MATRIX TAB", groupFx, i);
            }
            row ({ knob ("vibRate"), knob ("vibrato"), knob ("tremolo") });
            row ({ { &chorusMode, 96, 58 }, knob ("chRate"), knob ("chDepth"), knob ("chMix"), knob ("chVoices"), knob ("chSpread") });
            row ({ knob ("phRate"), knob ("phDepth"), knob ("phFb"), knob ("phMix") });
            row ({ knob ("wahSens"), knob ("wahRate"), knob ("wahDepth"), knob ("wahFreq"), knob ("wahQ"), knob ("wahMix") });
            row ({ { &vowelLane, 440, 80 }, knob ("vowNote"), { &vowelMode, 76, 58 }, { &vowelDir, 84, 58 }, knob ("vowRes"), knob ("vowMix"), knob ("vowGate") });
            row ({ knob ("dlTime"), { toggles[2], toggleW, toggleH }, knob ("dlFb"), knob ("dlTone"), knob ("dlMix") });
            byId["dlNote"]->slider->setBounds (byId["dlTime"]->slider->getBounds());
            vowelLane.setBounds (vowelLane.getX(), fxTop + 42, vowelLane.getWidth(), fxBottom - 8 - (fxTop + 42));
            row ({ { &reverbAlgo, 84, 58 }, knob ("rvSize"), knob ("rvDamp"), knob ("rvPre"), knob ("rvDry"), knob ("rvMix") });
        }

        backdrop->repaint();
    }
}
