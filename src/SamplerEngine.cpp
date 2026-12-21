// Jay - sampler engine (from the SFZ Player engine, see SamplerEngine.h)
#include "SamplerEngine.h"
#include "CaymanWavetables.h"

namespace jay
{
    // =========================================================================
    // Parameters
    // =========================================================================
    #define JAY_FLOAT_PARAMS(X) \
        X(ampAttack, 10.0f) X(ampHold, 0.0f) X(ampDecay, 200.0f) X(ampSustain, 1.0f) X(ampRelease, 300.0f) \
        X(ampVeltrack, 1.0f) \
        X(filterCutoff, 20000.0f) X(filterReso, 0.0f) X(filterKeytrack, 0.0f) \
        X(filtAttack, 10.0f) X(filtHold, 0.0f) X(filtDecay, 200.0f) X(filtSustain, 1.0f) X(filtRelease, 300.0f) \
        X(filtEnvAmount, 0.0f) X(portamentoTime, 100.0f) X(masterVolume, 1.0f) X(pitchBendRange, 2.0f) \
        X(pitchAttack, 0.0f) X(pitchHold, 0.0f) X(pitchDecay, 0.0f) X(pitchSustain, 0.0f) X(pitchRelease, 0.0f) \
        X(pitchEnvDepth, 0.0f) X(pitchKeytrack, 100.0f) X(pitchVeltrack, 0.0f) \
        X(unisonDetune, 20.0f) X(unisonSpread, 0.5f) X(heat, 0.0f) X(drive, 0.0f) X(subLevel, 0.0f) \
        X(loopSyncOrigBPM, 120.0f) X(loopSyncBars, 1.0f) X(loopSyncTargetBPM, 120.0f) \
        X(chorusRate, 0.25f) X(chorusDepth, 0.6f) X(chorusMix, 0.5f) X(chorusVoices, 6.0f) X(chorusSpread, 0.8f) \
        X(phaserRate, 0.5f) X(phaserDepth, 0.8f) X(phaserFeedback, 0.5f) X(phaserMix, 0.5f) \
        X(wahSens, 0.5f) X(wahFreq, 400.0f) X(wahQ, 0.6f) X(wahRate, 1.0f) X(wahDepth, 0.6f) X(wahMix, 1.0f) \
        X(vowelRes, 0.5f) X(vowelMix, 0.7f) X(vowelGate, 1.0f) \
        X(delayTime, 375.0f) X(delayFeedback, 0.45f) X(delayTone, 5000.0f) X(delayMix, 0.3f) \
        X(reverbSize, 0.5f) X(reverbDamp, 0.5f) X(reverbPre, 20.0f) X(reverbMix, 0.3f) X(reverbDry, 1.0f) \
        X(vibRate, 5.0f) X(vibrato, 20.0f) X(tremolo, 0.0f)

    namespace
    {
        constexpr int defaultVowels[8] { 0, 1, 2, 3, 4, 3, 2, 1 };
        constexpr int legacyFilterTypes[4] { SamplerEngine::Params::LowPass, SamplerEngine::Params::HighPass,
                                             SamplerEngine::Params::BandPass, SamplerEngine::Params::Notch };
        // in beats: the LFOs' and the vowel's note values, the delay's (as Cayman has them)
        constexpr double noteBeats[SamplerEngine::numNotes] { 16.0, 8.0, 4.0, 2.0, 1.0, 0.5, 0.25, 0.125, 3.0, 1.5, 0.75, 2.0 / 3.0, 1.0 / 3.0, 1.0 / 6.0 };
        constexpr double delayBeats[SamplerEngine::numNotes] { 0.125, 1.0 / 6.0, 0.25, 1.0 / 3.0, 0.375, 0.5, 2.0 / 3.0, 0.75, 1.0, 4.0 / 3.0, 1.5, 2.0, 3.0, 4.0 };
    }

    void SamplerEngine::Params::forEachLearnable (const std::function<void (const juce::String&, void*, int)>& f)
    {
        #define X(n, d) f (#n, &n, 0);
        JAY_FLOAT_PARAMS (X)
        #undef X
        f ("filterType", &filterType, 1);    f ("octaveOffset", &octaveOffset, 1); f ("playMode", &playMode, 1);
        f ("unison", &unison, 1);            f ("chorusMode", &chorusMode, 1);     f ("vowelNote", &vowelNote, 1);
        f ("reverbAlgo", &reverbAlgo, 1);    f ("polyVoices", &polyVoices, 1);     f ("delayNote", &delayNote, 1);
        f ("monoHoldStolen", &monoHoldStolen, 2); f ("monoRetrigNew", &monoRetrigNew, 2); f ("monoRetrigStolen", &monoRetrigStolen, 2);
        f ("loopSyncEnabled", &loopSyncEnabled, 2); f ("loopSyncToHost", &loopSyncToHost, 2);
        f ("vowelJump", &vowelJump, 2);      f ("vowelUpDown", &vowelUpDown, 2);   f ("delaySync", &delaySync, 2);
        for (int e = 0; e < numEffects; ++e) f ("effectOn" + juce::String (e), &effectOn[(size_t) e], 2);
        for (int i = 0; i < 2; ++i)
        {
            const juce::String l = "lfo" + juce::String (i + 1);
            auto& m = modLfo[(size_t) i];
            f (l + "Wave", &m.wave, 1);  f (l + "Rate", &m.rate, 0);   f (l + "Sync", &m.sync, 2);  f (l + "Note", &m.note, 1);
            f (l + "Depth", &m.depth, 0); f (l + "On", &m.on, 2);     f (l + "Delay", &m.delay, 0);
        }
    }

    void SamplerEngine::Params::save (juce::ValueTree& vt) const
    {
        #define X(n, d) vt.setProperty (#n, (double) n.load(), nullptr);
        JAY_FLOAT_PARAMS (X)
        #undef X
        vt.setProperty ("filterType", filterType.load(), nullptr);
        vt.setProperty ("filterTypes", numFilterTypes, nullptr);       // Cayman's list (older saves had four)
        vt.setProperty ("octaveOffset", octaveOffset.load(), nullptr);
        vt.setProperty ("playMode", playMode.load(), nullptr);
        vt.setProperty ("monoHoldStolen", monoHoldStolen.load(), nullptr);
        vt.setProperty ("monoRetrigNew", monoRetrigNew.load(), nullptr);
        vt.setProperty ("monoRetrigStolen", monoRetrigStolen.load(), nullptr);
        vt.setProperty ("loopSyncEnabled", loopSyncEnabled.load(), nullptr);
        vt.setProperty ("loopSyncToHost", loopSyncToHost.load(), nullptr);

        juce::StringArray vowels;
        for (auto& c : vowelColumns) vowels.add (juce::String (c.load()));
        vt.setProperty ("vowelColumns", vowels.joinIntoString (","), nullptr);
        vt.setProperty ("vowelNote", vowelNote.load(), nullptr);
        vt.setProperty ("vowelJump", vowelJump.load(), nullptr);
        vt.setProperty ("vowelUpDown", vowelUpDown.load(), nullptr);
        vt.setProperty ("reverbAlgo", reverbAlgo.load(), nullptr);
        vt.setProperty ("chorusMode", chorusMode.load(), nullptr);
        vt.setProperty ("polyVoices", polyVoices.load(), nullptr);
        vt.setProperty ("gateSteps", gateSteps.load(), nullptr);
        vt.setProperty ("delaySync", delaySync.load(), nullptr);
        vt.setProperty ("delayNote", delayNote.load(), nullptr);
        int on = 0;
        for (int e = 0; e < numEffects; ++e) on |= (effectOn[(size_t) e].load() ? 1 : 0) << e;
        vt.setProperty ("effectsOn", on, nullptr);
        vt.setProperty ("unison", unison.load(), nullptr);
        for (int i = 0; i < 2; ++i)
        {
            const auto& l = modLfo[(size_t) i];
            const juce::String p ("lfo" + juce::String (i + 1));
            vt.setProperty (p + "Wave", l.wave.load(), nullptr);
            vt.setProperty (p + "Rate", (double) l.rate.load(), nullptr);
            vt.setProperty (p + "Sync", l.sync.load(), nullptr);
            vt.setProperty (p + "Note", l.note.load(), nullptr);
            vt.setProperty (p + "Depth", (double) l.depth.load(), nullptr);
            vt.setProperty (p + "Routes", l.routes.load(), nullptr);
            vt.setProperty (p + "On", l.on.load(), nullptr);
            vt.setProperty (p + "Delay", (double) l.delay.load(), nullptr);
        }
    }

    void SamplerEngine::Params::load (const juce::ValueTree& vt)
    {
        #define X(n, d) n.store ((float) (double) vt.getProperty (#n, (double) d));
        JAY_FLOAT_PARAMS (X)
        #undef X
        const int type = (int) vt.getProperty ("filterType", 0);
        filterType.store (vt.hasProperty ("filterTypes") ? juce::jlimit (0, numFilterTypes - 1, type)
                                                          : legacyFilterTypes[juce::jlimit (0, 3, type)]);
        octaveOffset.store ((int) vt.getProperty ("octaveOffset", 0));
        playMode.store ((int) vt.getProperty ("playMode", 0));
        monoHoldStolen.store ((bool) vt.getProperty ("monoHoldStolen", true));
        monoRetrigNew.store ((bool) vt.getProperty ("monoRetrigNew", false));
        monoRetrigStolen.store ((bool) vt.getProperty ("monoRetrigStolen", false));
        loopSyncEnabled.store ((bool) vt.getProperty ("loopSyncEnabled", false));
        loopSyncToHost.store ((bool) vt.getProperty ("loopSyncToHost", true));

        const auto vowels = juce::StringArray::fromTokens (vt.getProperty ("vowelColumns").toString(), ",", "");
        for (int i = 0; i < 8; ++i)
            vowelColumns[(size_t) i].store (i < vowels.size() ? juce::jlimit (0, 4, vowels[i].getIntValue()) : defaultVowels[i]);
        vowelNote.store (juce::jlimit (0, numNotes - 1, (int) vt.getProperty ("vowelNote", 4)));
        vowelJump.store ((bool) vt.getProperty ("vowelJump", true));
        vowelUpDown.store ((bool) vt.getProperty ("vowelUpDown", false));
        reverbAlgo.store (juce::jlimit (0, 1, (int) vt.getProperty ("reverbAlgo", 0)));
        chorusMode.store (juce::jlimit (0, 1, (int) vt.getProperty ("chorusMode", 0)));   // a patch from before SUPER: classic
        polyVoices.store (juce::jlimit (1, maxVoices, (int) vt.getProperty ("polyVoices", 128)));
        gateSteps.store ((int) vt.getProperty ("gateSteps", 0xffff) & 0xffff);
        delaySync.store ((bool) vt.getProperty ("delaySync", false));
        delayNote.store (juce::jlimit (0, numNotes - 1, (int) vt.getProperty ("delayNote", 7)));
        unison.store (juce::jlimit (1, maxUnison, (int) vt.getProperty ("unison", 1)));

        // The lamps. A patch from before them: an effect was on when it was heard (its mix up); one
        // that was off gets the mix a switched-on effect starts with.
        if (vt.hasProperty ("effectsOn"))
        {
            const int on = (int) vt.getProperty ("effectsOn");
            for (int e = 0; e < numEffects; ++e) effectOn[(size_t) e].store ((on >> e & 1) != 0);
        }
        else if (vt.hasProperty ("chorusMix"))
        {
            auto was = [] (std::atomic<float>& mix, float start)
            {
                if (mix.load() > 0.0f) return true;
                mix.store (start);
                return false;
            };
            const bool gating = vowelGate.load() > 0.0f && (gateSteps.load() & 0xffff) != 0xffff;
            effectOn[eVibration].store (vibrato.load() > 0.0f || tremolo.load() > 0.0f);
            if (! effectOn[eVibration].load()) vibrato.store (20.0f);
            effectOn[eChorus].store (was (chorusMix, 0.5f));
            effectOn[ePhaser].store (was (phaserMix, 0.5f));
            effectOn[eWah].store (was (wahMix, 1.0f));
            effectOn[eVowel].store (was (vowelMix, 0.7f) || gating);
            effectOn[eDelay].store (was (delayMix, 0.3f));
            effectOn[eReverb].store (was (reverbMix, 0.3f));
        }
        else
            for (auto& e : effectOn) e.store (false);

        for (int i = 0; i < 2; ++i)
        {
            auto& l = modLfo[(size_t) i];
            const juce::String p ("lfo" + juce::String (i + 1));
            l.wave.store (juce::jlimit (0, numLfoWaves - 1, (int) vt.getProperty (p + "Wave", i == 0 ? 0 : 1)));
            l.rate.store ((float) (double) vt.getProperty (p + "Rate", i == 0 ? 2.0 : 0.5));
            l.sync.store ((bool) vt.getProperty (p + "Sync", false));
            l.note.store (juce::jlimit (0, numNotes - 1, (int) vt.getProperty (p + "Note", i == 0 ? 4 : 2)));
            l.depth.store ((float) (double) vt.getProperty (p + "Depth", 0.5));
            l.routes.store ((int) vt.getProperty (p + "Routes", 0));
            // (a patch from before the lamps: an LFO was in use when it was routed)
            l.on.store (vt.hasProperty (p + "On") ? (bool) vt.getProperty (p + "On")
                                                   : l.routes.load() != 0 && l.depth.load() > 0.0f);
            l.delay.store ((float) (double) vt.getProperty (p + "Delay", 0.0));

            // the AMP / FILTER / PITCH type it had for a while: now a matrix route (or the Vibration)
            const float amount = (float) (double) vt.getProperty (p + "Amount", 0.0);
            if (vt.hasProperty (p + "Type") && l.on.load() && amount > 0.0001f)
                if (! routeLegacy (l, juce::jlimit (0, 2, (int) vt.getProperty (p + "Type")), amount) && l.routes.load() == 0)
                    l.on.store (false);
        }

        // The SFZ Player's three LFOs, from a patch saved before LFO 1 and 2 had their types
        legacy = {};
        if (! vt.hasProperty ("lfo1Type"))
        {
            auto get = [&vt] (const char* n) { return (float) (double) vt.getProperty (n, 0.0); };
            legacy[0] = { get ("ampLfoRate"), juce::jlimit (0.0f, 1.0f, get ("ampLfoDepth")), get ("ampLfoDelay") };
            legacy[1] = { get ("filtLfoRate"), juce::jlimit (0.0f, 1.0f, get ("filtLfoDepth") / 4.0f), get ("filtLfoDelay") };
            legacy[2] = { get ("pitchLfoRate"), juce::jlimit (0.0f, 1.0f, get ("pitchLfoDepth") / 12.0f), get ("pitchLfoDelay") };
            adoptLegacyLfos();
        }
    }

    void SamplerEngine::Params::resetToDefaults()
    {
        load (juce::ValueTree ("Defaults"));
    }

    // An old amp or filter LFO: a route to VOLUME or CUTOFF (an LFO's MATRIX AMT moves a knob half
    // its travel either way at 100 %: the cutoff's travel is about 10 octaves, the volume's 0..2).
    // An old pitch LFO: the Vibration, at its rate and depth.
    bool SamplerEngine::Params::routeLegacy (ModLfo& l, int type, float amount)
    {
        amount = juce::jlimit (0.0f, 1.0f, amount);
        if (type == 2)
        {
            effectOn[eVibration].store (true);
            if (! l.sync.load()) vibRate.store (juce::jlimit (0.1f, 20.0f, l.rate.load()));
            vibrato.store (juce::jlimit (0.0f, 100.0f, amount * 1200.0f));
            return false;
        }
        const int d = type == 0 ? dVolume : dCutoff;
        const float want = type == 0 ? amount * 0.5f : amount * 0.8f;
        if (l.routes.load() == 0) l.depth.store (juce::jlimit (0.0f, 1.0f, want));
        l.routes.store (l.routes.load() | (1 << d));
        l.on.store (true);
        return true;
    }

    // Each old LFO in use: amp and filter take an LFO switched off, pitch the Vibration
    void SamplerEngine::Params::adoptLegacyLfos()
    {
        for (int t = 0; t < 3; ++t)
        {
            const auto& g = legacy[(size_t) t];
            if (g.rate <= 0.01f || g.amount <= 0.0001f) continue;
            // (an SFZ sends this once per opcode: the LFO already sent there is the one to update)
            const int d = t == 0 ? dVolume : dCutoff;
            ModLfo* slot = nullptr;
            for (auto& l : modLfo) if (slot == nullptr && l.on.load() && (l.routes.load() >> d & 1) != 0) slot = &l;
            for (auto& l : modLfo) if (slot == nullptr && ! l.on.load()) slot = &l;
            ModLfo scratch;
            auto& l = t < 2 && slot != nullptr ? *slot : scratch;   // (pitch: the Vibration, no LFO)
            if (t < 2 && slot == nullptr) continue;
            l.wave.store (0);
            l.sync.store (false);
            l.rate.store (juce::jlimit (0.05f, 20.0f, g.rate));
            if (t < 2)
            {
                l.routes.store (0);
                l.delay.store (juce::jlimit (0.0f, 5000.0f, g.delay));
            }
            routeLegacy (l, t, g.amount);
        }
    }

    void SamplerEngine::Params::applySfzOpcode (const juce::String& key, const juce::String& val)
    {
        const float f = val.getFloatValue();
        // the SFZ Player's LFOs: amp depth in dB, the filter's and the pitch's in cents
        const bool lfo = key.contains ("lfo_");
        if      (key == "amplfo_freq")    legacy[0].rate = f;
        else if (key == "amplfo_depth")   legacy[0].amount = 1.0f - std::pow (10.0f, -std::abs (f) / 10.0f);
        else if (key == "amplfo_delay")   legacy[0].delay = f * 1000.0f;
        else if (key == "fillfo_freq")    legacy[1].rate = f;
        else if (key == "fillfo_depth")   legacy[1].amount = std::abs (f) / 4800.0f;
        else if (key == "fillfo_delay")   legacy[1].delay = f * 1000.0f;
        else if (key == "pitchlfo_freq")  legacy[2].rate = f;
        else if (key == "pitchlfo_depth") legacy[2].amount = std::abs (f) / 1200.0f;
        else if (key == "pitchlfo_delay") legacy[2].delay = f * 1000.0f;
        else if (key == "fil_keytrack")   filterKeytrack.store (f);
        else if (key == "ampeg_attack")   ampAttack.store (f * 1000.0f);
        else if (key == "ampeg_hold")     ampHold.store (f * 1000.0f);
        else if (key == "ampeg_decay")    ampDecay.store (f * 1000.0f);
        else if (key == "ampeg_sustain")  ampSustain.store (juce::jlimit (0.0f, 1.0f, f / 100.0f));
        else if (key == "ampeg_release")  ampRelease.store (f * 1000.0f);
        else if (key == "amp_veltrack")   ampVeltrack.store (juce::jlimit (0.0f, 1.0f, f / 100.0f));
        else if (key == "pitch_keytrack") pitchKeytrack.store (f);
        else if (key == "pitch_veltrack") pitchVeltrack.store (f);
        else if (key == "cutoff")         filterCutoff.store (juce::jlimit (20.0f, 20000.0f, f));
        else if (key == "resonance")      filterReso.store (juce::jlimit (0.0f, 0.99f, f / 24.0f));
        else if (key == "fil_type")
        {
            // SFZ's names for the ones it has; the rest of Cayman's keep the nearest when exported
            const bool four = val.contains ("4p") || val.contains ("6p");
            if (val.startsWith ("hpf"))      filterType.store (four ? HighPass24 : HighPass);
            else if (val.startsWith ("bpf")) filterType.store (four ? BandPass24 : BandPass);
            else if (val.startsWith ("brf")) filterType.store (Notch);
            else if (val == "peq" || val.startsWith ("pkf")) filterType.store (7);
            else if (val.startsWith ("lsh")) filterType.store (8);
            else if (val.startsWith ("hsh")) filterType.store (9);
            else if (val.startsWith ("comb")) filterType.store (13);
            else                             filterType.store (four ? LowPass24 : LowPass);
        }
        else if (key == "bend_up")        pitchBendRange.store (juce::jlimit (0.0f, 24.0f, f / 100.0f));
        if (lfo) adoptLegacyLfos();
    }

    juce::String SamplerEngine::Params::sfzGlobalSection() const
    {
        juce::String s;
        s << "ampeg_attack=" << juce::String (ampAttack.load() / 1000.0f, 4) << "\n";
        if (ampHold.load() > 0.01f) s << "ampeg_hold=" << juce::String (ampHold.load() / 1000.0f, 4) << "\n";
        s << "ampeg_decay=" << juce::String (ampDecay.load() / 1000.0f, 4) << "\n";
        s << "ampeg_sustain=" << juce::String (ampSustain.load() * 100.0f, 1) << "\n";
        s << "ampeg_release=" << juce::String (ampRelease.load() / 1000.0f, 4) << "\n";
        if (ampVeltrack.load() < 0.999f) s << "amp_veltrack=" << juce::String (ampVeltrack.load() * 100.0f, 1) << "\n";

        const float cut = filterCutoff.load(), res = filterReso.load();
        if (cut < 19999.0f || res > 0.01f || filterType.load() != LowPass)
        {
            // Cayman's types as SFZ names them; Dirty LP, Ladder and Acid are 24 dB low passes there,
            // the formant a band pass, the combs a comb; the phaser has none in SFZ (left out)
            static const char* const types[numFilterTypes] { "lpf_2p", "lpf_4p", "hpf_2p", "hpf_4p", "bpf_2p", "bpf_4p", "brf_2p", "peq",
                                                             "lsh", "hsh", "lpf_4p", "lpf_4p", "bpf_2p", "comb", "comb", nullptr, "lpf_4p" };
            const auto* type = types[juce::jlimit (0, numFilterTypes - 1, filterType.load())];
            if (type != nullptr) s << "fil_type=" << type << "\ncutoff=" << (int) cut << "\n";
            if (type != nullptr && res > 0.01f) s << "resonance=" << juce::String (res * 24.0f, 1) << "\n";
        }
        if (std::abs (filterKeytrack.load()) > 0.1f) s << "fil_keytrack=" << (int) filterKeytrack.load() << "\n";

        // LFO 1 and 2 on CUTOFF or VOLUME as the SFZ Player's filter and amp LFOs (synced ones at
        // 120 BPM), the Vibration as its pitch LFO
        bool written[3] {};
        auto lfoOut = [&s] (const char* prefix, double rate, double depth, float delayMs)
        {
            s << prefix << "_freq=" << juce::String (rate, 3) << "\n";
            s << prefix << "_depth=" << juce::String (depth, 1) << "\n";
            if (delayMs > 0.5f) s << prefix << "_delay=" << juce::String (delayMs / 1000.0f, 3) << "\n";
        };
        for (const auto& l : modLfo)
        {
            const float a = juce::jlimit (0.0f, 1.0f, l.depth.load());
            if (! l.on.load() || a <= 0.0001f) continue;
            const double rate = l.sync.load() ? 2.0 / noteBeats[juce::jlimit (0, numNotes - 1, l.note.load())] : (double) l.rate.load();
            const int routes = l.routes.load();
            if ((routes >> dVolume & 1) != 0 && ! written[0])
            {
                written[0] = true;
                lfoOut ("amplfo", rate, -10.0 * std::log10 (juce::jmax (0.001, 1.0 - juce::jmin (0.999, 2.0 * (double) a))), l.delay.load());
            }
            if ((routes >> dCutoff & 1) != 0 && ! written[1])
            {
                written[1] = true;
                lfoOut ("fillfo", rate, (double) a / 0.8 * 4800.0, l.delay.load());
            }
        }
        if (effectOn[eVibration].load() && vibrato.load() > 0.0f)
            lfoOut ("pitchlfo", (double) vibRate.load(), (double) vibrato.load(), 0.0f);

        const int bend = (int) (pitchBendRange.load() * 100.0f);
        if (bend > 0) s << "bend_up=" << bend << "\nbend_down=" << -bend << "\n";
        return s;
    }

    // =========================================================================
    // Names and the matrix's destinations
    // =========================================================================
    const char* const SamplerEngine::noteNames[numNotes]
        { "4/1", "2/1", "1/1", "1/2", "1/4", "1/8", "1/16", "1/32", "1/2 D", "1/4 D", "1/8 D", "1/4 T", "1/8 T", "1/16 T" };
    const char* const SamplerEngine::delayNoteNames[numNotes]
        { "1/32", "1/16 T", "1/16", "1/8 T", "1/16 D", "1/8", "1/4 T", "1/8 D", "1/4", "1/2 T", "1/4 D", "1/2", "1/2 D", "1/1" };
    const char* const SamplerEngine::lfoWaveNames[numLfoWaves]
        { "Sine", "Triangle", "Square", "Random", "Pulse 25", "Pulse 10", "Double Saw", "Organ", "Vox", "Glass", "Sync", "FM", "Fold", "Crush", "Metal", "Grit" };

    namespace
    {
        // the LFOs' waves from the fifth on: Cayman's wavetables, built once (never while playing)
        const caymanwt::Bank& wavetables()
        {
            static const caymanwt::Bank bank = []
            {
                caymanwt::Bank built;
                built.build();
                return built;
            }();
            return bank;
        }

        double lfoAt (int shape, double phase, double randomNow) noexcept
        {
            if (shape >= 4)
                return juce::jlimit (-1.0, 1.0, (double) wavetables().read (juce::jmin (shape, caymanwt::numTables - 1), 3, (float) phase) / 0.9);
            switch (shape)
            {
                case 1:  return 1.0 - 4.0 * std::abs (phase - 0.5);
                case 2:  return phase < 0.5 ? 1.0 : -1.0;
                case 3:  return randomNow;
                default: return std::sin (juce::MathConstants<double>::twoPi * phase);
            }
        }
    }

    // The ranges the Play tab's knobs turn through
    const SamplerEngine::DestinationSpec SamplerEngine::destinations[numDestinations]
    {
        { "CUTOFF",     20.0f, 20000.0f, true },  { "RESONANCE", 0.0f, 0.99f, false }, { "ENV AMOUNT", -1.0f, 1.0f, false },
        { "KEY TRACK",  0.0f, 100.0f, false },    { "ATTACK", 0.1f, 5000.0f, true },   { "DECAY", 0.1f, 5000.0f, true },
        { "SUSTAIN",    0.0f, 1.0f, false },      { "RELEASE", 0.1f, 10000.0f, true }, { "VELOCITY", 0.0f, 1.0f, false },
        { "VOLUME",     0.0f, 2.0f, false },      { "CHORUS MIX", 0.0f, 1.0f, false }, { "PHASER MIX", 0.0f, 1.0f, false },
        { "WAH FREQ",   80.0f, 1500.0f, true },   { "DELAY MIX", 0.0f, 1.0f, false },  { "REVERB WET", 0.0f, 1.0f, false }
    };

    float SamplerEngine::toTravel (const DestinationSpec& d, float v)
    {
        if (d.log)
            return juce::jlimit (0.0f, 1.0f, std::log (juce::jmax (v, d.mn) / d.mn) / std::log (d.mx / d.mn));
        return juce::jlimit (0.0f, 1.0f, (v - d.mn) / (d.mx - d.mn));
    }

    float SamplerEngine::fromTravel (const DestinationSpec& d, float t)
    {
        t = juce::jlimit (0.0f, 1.0f, t);
        return d.log ? d.mn * std::pow (d.mx / d.mn, t) : d.mn + t * (d.mx - d.mn);
    }

    // =========================================================================
    // DSP parts
    // =========================================================================
    void SamplerEngine::AHDSR::noteOn (float aMs, float hMs, float dMs, float sus, double sr)
    {
        sustainLevel = sus;
        attackRate  = (aMs > 0.1f) ? 1.0f / (float) (sr * aMs / 1000.0) : 1.0f;
        holdSamples = (float) (sr * hMs / 1000.0);
        decayRate   = (dMs > 0.1f) ? 1.0f / (float) (sr * dMs / 1000.0) : 1.0f;
        holdCounter = 0;
        stage = Attack;
    }

    void SamplerEngine::AHDSR::noteOff (float rMs, double sr)
    {
        releaseRate = (rMs > 0.1f) ? 1.0f / (float) (sr * rMs / 1000.0) : 1.0f;
        if (stage != Idle) stage = Release;
    }

    void SamplerEngine::AHDSR::follow (float aMs, float dMs, float sus, float rMs, double sr)
    {
        if (stage == Attack) attackRate = (aMs > 0.1f) ? 1.0f / (float) (sr * aMs / 1000.0) : 1.0f;
        decayRate = (dMs > 0.1f) ? 1.0f / (float) (sr * dMs / 1000.0) : 1.0f;
        if (stage != Release) sustainLevel = sus;
        else releaseRate = (rMs > 0.1f) ? 1.0f / (float) (sr * rMs / 1000.0) : 1.0f;
    }

    float SamplerEngine::AHDSR::process()
    {
        switch (stage)
        {
            case Attack:  level += attackRate; if (level >= 1.0f) { level = 1.0f; stage = Hold; holdCounter = 0; } break;
            case Hold:    if ((float) ++holdCounter >= holdSamples) stage = Decay; break;
            case Decay:   level -= (1.0f - sustainLevel) * decayRate; if (level <= sustainLevel) { level = sustainLevel; stage = Sustain; } break;
            case Release: level -= level * releaseRate; if (level < 0.0001f) { level = 0.0f; stage = Idle; } break;
            case Sustain: level += (sustainLevel - level) * 0.002f; break;   // a moved sustain, gently
            case Idle:    break;
        }
        return level;
    }

    void SamplerEngine::WSOLA::prepare (double sr, double ratio, juce::int64 srcLen)
    {
        speedRatio = juce::jlimit (0.25, 4.0, ratio);
        srcLength = srcLen;
        windowSize = juce::jlimit (256, 8192, (int) (sr * 0.040));
        hopSynthesis = windowSize / 2;
        searchRange = windowSize / 4;
        sourcePosition = 0.0;
        writePos = readPos = available = 0;
        active = true;
        for (int i = 0; i < windowSize; ++i)
            hannWin[i] = 0.5f * (1.0f - std::cos (2.0f * juce::MathConstants<float>::pi * (float) i / (float) (windowSize - 1)));
        std::memset (bufL, 0, sizeof (bufL));
        std::memset (bufR, 0, sizeof (bufR));
    }

    void SamplerEngine::WSOLA::writeGrain (const float* srcL, const float* srcR, int srcLen, int numCh)
    {
        if (windowSize <= 0 || srcLen <= 0) return;
        const double sourceHop = (double) hopSynthesis * speedRatio;
        const int basePos = (int) sourcePosition;

        int bestOff = 0;
        float bestCorr = -1e30f;
        const int checkLen = juce::jmin (hopSynthesis, windowSize / 2);
        for (int off = -searchRange; off <= searchRange; off += 2)
        {
            float corr = 0.0f;
            for (int j = 0; j < checkLen; j += 4)
                corr += srcL[wrap (basePos + off + j, srcLen)] * bufL[(readPos + available + j) % maxBufSize];
            if (corr > bestCorr) { bestCorr = corr; bestOff = off; }
        }

        const int grainStart = wrap (basePos + bestOff, srcLen);
        for (int i = 0; i < windowSize; ++i)
        {
            const int si = wrap (grainStart + i, srcLen);
            const int oi = (writePos + i) % maxBufSize;
            bufL[oi] += srcL[si] * hannWin[i];
            bufR[oi] += (numCh >= 2 ? srcR[si] : srcL[si]) * hannWin[i];
        }
        available += hopSynthesis;
        writePos = (writePos + hopSynthesis) % maxBufSize;
        sourcePosition += sourceHop;
        if (sourcePosition >= (double) srcLen) sourcePosition -= (double) srcLen;
    }

    bool SamplerEngine::WSOLA::readSample (float& outL, float& outR)
    {
        if (available <= 0) return false;
        outL = bufL[readPos]; outR = bufR[readPos];
        bufL[readPos] = bufR[readPos] = 0.0f;
        readPos = (readPos + 1) % maxBufSize;
        --available;
        return true;
    }

    void SamplerEngine::Voice::reset()
    {
        active = false; note = -1; velocity = 0; zone = -1;
        playPosition = 0.0; currentPitch = targetPitch = portaRate = 0.0; portaActive = false;
        velocityGain = zoneGain = 1.0f;
        ampEnv = {}; filtEnv = {}; pitchEnv = {};
        filterCountdown = 0;     // the filters are cleared as a note starts
        age = 0; subPhase = 0.0; uniLive = 1;
        looping = false; loopStart = loopEnd = 0; sourceRate = 44100.0;
        useStretcher = false;
        stretcher = nullptr;     // back to the engine (the next voice to take it prepares it)
    }

    // =========================================================================
    // Engine
    // =========================================================================
    SamplerEngine::SamplerEngine()
    {
        voices.resize (maxVoices);
        stretchers.resize (maxStretchers);
        heldNotes.reserve (128);
        resetVoices();
        prepare (44100.0, 512);     // the filters, the effects (the host prepares again with its rate)
    }

    void SamplerEngine::prepare (double sr, int maxBlock)
    {
        wavetables();      // built here the first time, never while playing
        const juce::SpinLock::ScopedLockType l (instrumentLock);
        sampleRate = sr > 0 ? sr : 44100.0;
        for (auto& v : voices)
        {
            v.filterL.prepare (sampleRate);
            v.filterR.prepare (sampleRate);
        }
        chorusFx.prepare (sampleRate);
        superChorus.prepare (sampleRate);
        phaserFx.prepare (sampleRate);
        wahFx.prepare (sampleRate);
        vowelFx.prepare (sampleRate);
        delayFx.prepare (sampleRate);
        reverbFx.prepare (sampleRate);
        phaserOn = wahOn = vowelOn = delayOn = reverbOn = false;
        gateLevel = 1.0f;
        spare.assign ((size_t) juce::jmax (512, maxBlock), 0.0f);
        lfoPhase[0] = lfoPhase[1] = vibPhase = 0.0;
        resetVoices();
    }

    void SamplerEngine::resetVoices()
    {
        for (auto& v : voices) v.reset();
        heldNotes.clear();
        pitchBend = 0.0f;
    }

    void SamplerEngine::setInstrument (InstrumentPtr next)
    {
        {
            const juce::SpinLock::ScopedLockType l (instrumentLock);
            std::swap (instrument, next);
        }
        // 'next' now holds the old instrument and is released here, off the audio thread
    }

    InstrumentPtr SamplerEngine::getInstrument() const
    {
        const juce::SpinLock::ScopedLockType l (instrumentLock);
        return instrument;
    }

    int SamplerEngine::monoMode() const
    {
        if (params.monoHoldStolen.load())   return 1;
        if (params.monoRetrigNew.load())    return 2;
        if (params.monoRetrigStolen.load()) return 3;
        return 1;
    }

    double SamplerEngine::pitchFor (const Zone& z, int note) const
    {
        return (double) (note - z.keycenter) * (double) params.pitchKeytrack.load() / 100.0
             + (double) z.tuneCents / 100.0;
    }

    void SamplerEngine::scanBpmLayers (const Instrument& inst)
    {
        numBpmLayers = 0;
        for (auto& z : inst.zones)
        {
            if (z.bpm <= 0) continue;
            bool known = false;
            for (int i = 0; i < numBpmLayers; ++i) known = known || bpmLayers[(size_t) i] == z.bpm;
            if (! known && numBpmLayers < (int) bpmLayers.size()) bpmLayers[(size_t) numBpmLayers++] = z.bpm;
        }
        if (numBpmLayers < 2) numBpmLayers = 0;   // one tempo: nothing to choose
    }

    int SamplerEngine::findZone (const Instrument& inst, int note, int velocity, bool advance)
    {
        const int rr = roundRobin;
        int best = -1, bestRange = 1000;
        for (int i = 0; i < (int) inst.zones.size(); ++i)
        {
            const auto& z = inst.zones[(size_t) i];
            if (note < z.lokey || note > z.hikey || velocity < z.lovel || velocity > z.hivel) continue;
            if (z.seqLength > 1 && (rr % z.seqLength) + 1 != z.seqPosition) continue;
            if (bpmLayer > 0 && z.bpm > 0 && z.bpm != bpmLayer) continue;
            const int range = z.hikey - z.lokey;
            if (range < bestRange) { bestRange = range; best = i; }
        }
        if (advance) ++roundRobin;
        return best;
    }

    SamplerEngine::Voice* SamplerEngine::allocateVoice()
    {
        // within the POLY VOICES limit (voices above it, playing when it was lowered, finish on their own)
        const int n = juce::jlimit (1, maxVoices, params.polyVoices.load());
        for (int i = 0; i < n; ++i) if (! voices[(size_t) i].active) return &voices[(size_t) i];
        // Steal the quietest voice that is releasing, else the oldest
        Voice* steal = nullptr;
        for (int i = 0; i < n; ++i)
        {
            auto& v = voices[(size_t) i];
            if (v.ampEnv.stage == AHDSR::Release && (steal == nullptr || v.ampEnv.level < steal->ampEnv.level))
                steal = &v;
        }
        if (steal == nullptr)
        {
            steal = &voices[0];
            for (int i = 1; i < n; ++i)
                if (voices[(size_t) i].age < steal->age) steal = &voices[(size_t) i];
        }
        steal->reset();
        return steal;
    }

    // A stretcher no playing voice has (an ended voice may still point at one it had)
    SamplerEngine::WSOLA* SamplerEngine::claimStretcher()
    {
        std::array<bool, maxStretchers> used {};
        for (auto& v : voices)
            if (v.active && v.stretcher != nullptr) used[(size_t) (v.stretcher - stretchers.data())] = true;
        for (int i = 0; i < maxStretchers; ++i)
            if (! used[(size_t) i]) return &stretchers[(size_t) i];
        return nullptr;
    }

    void SamplerEngine::startVoice (const Instrument& inst, Voice& v, int note, int velocity, int zi, bool glide)
    {
        const auto& z = inst.zones[(size_t) zi];
        const double oldPitch = v.currentPitch;
        auto& p = params;

        v.active = true;
        v.note = note;
        v.velocity = velocity;
        v.zone = zi;
        const float vt = p.ampVeltrack.load();
        v.velocityGain = (1.0f - vt) + vt * (float) velocity / 127.0f;
        v.zoneGain = juce::Decibels::decibelsToGain (z.volumeDb);
        v.looping = z.loop && z.loopEnd > z.loopStart;
        v.loopStart = z.loopStart;
        v.loopEnd = juce::jmin<juce::int64> (z.loopEnd, z.audio.getNumSamples());
        v.sourceRate = z.sampleRate;
        v.playPosition = (double) z.offset;
        v.targetPitch = pitchFor (z, note) + (double) p.pitchVeltrack.load() * velocity / 127.0 / 100.0;

        if (glide && p.portamentoTime.load() > 0.1f)
        {
            v.currentPitch = oldPitch;
            const double steps = sampleRate * (double) p.portamentoTime.load() / 1000.0;
            v.portaRate = std::abs (v.targetPitch - v.currentPitch) / juce::jmax (1.0, steps);
            v.portaActive = true;
        }
        else
        {
            v.currentPitch = v.targetPitch;
            v.portaActive = false;
        }

        v.filterL.setType (p.filterType.load()); v.filterR.setType (p.filterType.load());
        v.filterL.reset(); v.filterR.reset();
        v.filterCountdown = 0;
        v.ampEnv.noteOn (live.attack, p.ampHold.load(), live.decay, live.sustain, sampleRate);
        v.filtEnv.noteOn (p.filtAttack.load(), p.filtHold.load(), p.filtDecay.load(), p.filtSustain.load(), sampleRate);
        v.pitchEnv.noteOn (p.pitchAttack.load(), p.pitchHold.load(), p.pitchDecay.load(), p.pitchSustain.load(), sampleRate);
        v.age = ++voiceOrder;    // the oldest is stolen first
        v.uniLive = 1;          // the unison's copies start where the note does
        v.subPhase = 0.0;
        v.noteCut = random.nextFloat() * 2.0f - 1.0f;      // the heat: this note's own cutoff and level
        v.noteLevel = random.nextFloat() * 2.0f - 1.0f;
        v.drift = v.driftTarget = random.nextFloat() * 2.0f - 1.0f;

        // (a stretcher of its own, from the engine's: none free, it plays unstretched)
        v.stretcher = nullptr;   // (one left from an ended note may be another voice's by now)
        if (p.loopSyncEnabled.load() && (v.stretcher = claimStretcher()) != nullptr)
        {
            const float orig = juce::jmax (20.0f, z.bpm > 0 ? (float) z.bpm : p.loopSyncOrigBPM.load());
            const float target = juce::jmax (20.0f, p.loopSyncToHost.load() ? (float) hostBpm : p.loopSyncTargetBPM.load());
            v.origBpm = orig;
            const juce::int64 srcLen = z.audio.getNumSamples();
            const double barSec = (60.0 / (double) orig) * 4.0 * (double) p.loopSyncBars.load();
            auto barLen = (juce::int64) (barSec * z.sampleRate);
            if (barLen > srcLen) barLen = srcLen;
            if (barLen < 1024) barLen = srcLen;

            v.useStretcher = true;
            v.stretcher->prepare (sampleRate, (double) target / (double) orig, barLen);
            v.looping = true;
            v.currentPitch = v.targetPitch = 0.0;   // the stretcher changes tempo, never pitch
            v.portaActive = false;
        }
        else
        {
            v.useStretcher = false;
        }
    }

    void SamplerEngine::retarget (const Instrument& inst, Voice& v, int note, int zi, bool retrigger, bool resetPosition)
    {
        const auto& z = inst.zones[(size_t) zi];
        auto& p = params;
        v.note = note;
        v.zone = zi;
        v.zoneGain = juce::Decibels::decibelsToGain (z.volumeDb);
        v.sourceRate = z.sampleRate;
        v.looping = z.loop && z.loopEnd > z.loopStart;
        v.loopStart = z.loopStart;
        v.loopEnd = juce::jmin<juce::int64> (z.loopEnd, z.audio.getNumSamples());
        v.targetPitch = pitchFor (z, note);
        if (v.playPosition >= z.audio.getNumSamples() - 1) v.playPosition = 0.0;

        const float glide = p.portamentoTime.load();
        if (glide > 0.1f)
        {
            const double steps = sampleRate * (double) glide / 1000.0;
            v.portaRate = std::abs (v.targetPitch - v.currentPitch) / juce::jmax (1.0, steps);
            v.portaActive = true;
        }
        else
        {
            v.currentPitch = v.targetPitch;
            v.portaActive = false;
        }

        if (retrigger)
        {
            v.ampEnv.noteOn (live.attack, p.ampHold.load(), live.decay, live.sustain, sampleRate);
            v.filtEnv.noteOn (p.filtAttack.load(), p.filtHold.load(), p.filtDecay.load(), p.filtSustain.load(), sampleRate);
            v.pitchEnv.noteOn (p.pitchAttack.load(), p.pitchHold.load(), p.pitchDecay.load(), p.pitchSustain.load(), sampleRate);
        }
        if (resetPosition) { v.playPosition = (double) z.offset; v.uniLive = 1; }
    }

    void SamplerEngine::noteOn (const Instrument& inst, int note, int velocity)
    {
        // a note from silence (no key down) starts the LFOs' delay again
        bool held = false;
        for (auto& v : voices)
            if (v.active && v.ampEnv.stage != AHDSR::Release && v.ampEnv.stage != AHDSR::Idle) { held = true; break; }
        if (! held) lfoAge = 0;

        const int n = juce::jlimit (0, 127, note + params.octaveOffset.load() * 12);
        const int zi = findZone (inst, n, velocity, true);
        if (zi < 0 || inst.zones[(size_t) zi].audio.getNumSamples() == 0) return;

        if (params.playMode.load() == Params::Poly)
        {
            startVoice (inst, *allocateVoice(), n, velocity, zi, false);
            return;
        }

        heldNotes.erase (std::remove (heldNotes.begin(), heldNotes.end(), n), heldNotes.end());
        if (heldNotes.size() < 128) heldNotes.push_back (n);

        Voice* existing = nullptr;
        for (auto& v : voices)
            if (v.active && v.ampEnv.stage != AHDSR::Idle && v.ampEnv.stage != AHDSR::Release) { existing = &v; break; }

        const int mode = monoMode();
        if (mode == 1)                       // hold stolen: glide, keep the envelope
        {
            if (existing != nullptr) retarget (inst, *existing, n, zi, false, false);
            else startVoice (inst, *allocateVoice(), n, velocity, zi, false);
        }
        else if (mode == 2)                  // retrigger new
        {
            for (auto& v : voices)
                if (v.active) v.ampEnv.noteOff (5.0f, sampleRate);
            auto* v = allocateVoice();
            if (existing != nullptr) v->currentPitch = existing->currentPitch;
            startVoice (inst, *v, n, velocity, zi, existing != nullptr);
        }
        else                                 // retrigger stolen: keep the position, new envelopes
        {
            if (existing != nullptr)
            {
                existing->velocity = velocity;
                const float vt = params.ampVeltrack.load();
                existing->velocityGain = (1.0f - vt) + vt * (float) velocity / 127.0f;
                retarget (inst, *existing, n, zi, true, false);
                existing->age = 0;
            }
            else startVoice (inst, *allocateVoice(), n, velocity, zi, false);
        }
    }

    void SamplerEngine::noteOff (const Instrument& inst, int note)
    {
        const int n = juce::jlimit (0, 127, note + params.octaveOffset.load() * 12);
        auto release = [this] (Voice& v)
        {
            v.ampEnv.noteOff (live.release, sampleRate);
            v.filtEnv.noteOff (params.filtRelease.load(), sampleRate);
            v.pitchEnv.noteOff (params.pitchRelease.load(), sampleRate);
        };

        if (params.playMode.load() == Params::Poly)
        {
            for (auto& v : voices)
                if (v.active && v.note == n && v.ampEnv.stage != AHDSR::Release) release (v);
            return;
        }

        heldNotes.erase (std::remove (heldNotes.begin(), heldNotes.end(), n), heldNotes.end());
        if (heldNotes.empty())
        {
            for (auto& v : voices) if (v.active) release (v);
            return;
        }

        // Return to the previous held note
        const int back = heldNotes.back();
        const int zi = findZone (inst, back, 64, false);
        if (zi < 0) return;
        for (auto& v : voices)
            if (v.active && v.ampEnv.stage != AHDSR::Idle && v.ampEnv.stage != AHDSR::Release)
            {
                const int mode = monoMode();
                retarget (inst, v, back, zi, mode != 1, mode == 2);
                break;
            }
    }

    void SamplerEngine::allNotesOff()
    {
        for (auto& v : voices)
            if (v.active) v.ampEnv.noteOff (5.0f, sampleRate);
        heldNotes.clear();
    }

    void SamplerEngine::handleMidi (const Instrument& inst, const juce::MidiMessage& m)
    {
        if (m.isNoteOn())                               noteOn (inst, m.getNoteNumber(), m.getVelocity());
        else if (m.isNoteOff())                         noteOff (inst, m.getNoteNumber());
        else if (m.isAllNotesOff() || m.isAllSoundOff()) allNotesOff();
        else if (m.isPitchWheel())                      pitchBend = (float) (m.getPitchWheelValue() - 8192) / 8192.0f;
        else if (m.isController() && m.getControllerNumber() == 1) modWheel = (float) m.getControllerValue() / 127.0f;
    }

    // =========================================================================
    // The matrix and the vibration, every controlStep samples
    // =========================================================================
    void SamplerEngine::updateControls (int samples)
    {
        auto& p = params;
        live.cutoff = p.filterCutoff.load();   live.resonance = p.filterReso.load();
        live.envAmount = p.filtEnvAmount.load(); live.keyTrack = p.filterKeytrack.load();
        live.attack = p.ampAttack.load();      live.decay = p.ampDecay.load();
        live.sustain = p.ampSustain.load();    live.release = p.ampRelease.load();
        live.velTrack = p.ampVeltrack.load();  live.volume = p.masterVolume.load();
        live.chorusMix = p.chorusMix.load();   live.phaserMix = p.phaserMix.load();
        live.wahFreq = p.wahFreq.load();       live.delayMix = p.delayMix.load();
        live.reverbMix = p.reverbMix.load();
        live.wahMix = p.wahMix.load();         live.vowelMix = p.vowelMix.load();
        auto on = [&p] (int e) { return p.effectOn[(size_t) e].load (std::memory_order_relaxed); };

        // the two LFOs: free, or a note value at the tempo
        double value[2];
        int routes[2];
        float depth[2];
        for (int i = 0; i < 2; ++i)
        {
            const auto& l = p.modLfo[(size_t) i];
            value[i] = lfoAt (l.wave.load(), lfoPhase[i], lfoRandom[i]);
            const bool lfoOn = l.on.load();
            routes[i] = lfoOn ? l.routes.load() : 0;
            // its DELAY: faded in since a note started from silence
            const double delaySamples = juce::jmax (0.0f, l.delay.load()) * sampleRate / 1000.0;
            const float fade = delaySamples > 1.0 ? (float) juce::jlimit (0.0, 1.0, (double) lfoAge / delaySamples) : 1.0f;
            depth[i] = juce::jlimit (0.0f, 1.0f, l.depth.load()) * fade;
            lfoShown[(size_t) i].store ((float) value[i], std::memory_order_relaxed);
            const double hz = l.sync.load() ? hostBpm / 60.0 / noteBeats[juce::jlimit (0, numNotes - 1, l.note.load())]
                                            : (double) juce::jmax (0.01f, l.rate.load());
            lfoPhase[i] += hz * samples / sampleRate;
            if (lfoPhase[i] >= 1.0)
            {
                lfoPhase[i] -= std::floor (lfoPhase[i]);
                lfoRandom[i] = random.nextDouble() * 2.0 - 1.0;
            }
        }

        lfoAge = juce::jmin (lfoAge + samples, (long long) 1 << 40);

        // the routed knobs, each moved through its own travel (as if turned there)
        envelopesRouted = false;
        for (int d = 0; d < numDestinations; ++d)
        {
            float offset = 0.0f;
            for (int i = 0; i < 2; ++i)
                if ((routes[i] >> d & 1) != 0) offset += depth[i] * 0.5f * (float) value[i];
            modShown[(size_t) d].store (offset, std::memory_order_relaxed);
            if (std::abs (offset) < 1.0e-5f) continue;

            float* target = nullptr;
            switch (d)
            {
                case dCutoff:     target = &live.cutoff; break;
                case dResonance:  target = &live.resonance; break;
                case dEnvAmount:  target = &live.envAmount; break;
                case dKeyTrack:   target = &live.keyTrack; break;
                case dAttack:     target = &live.attack; envelopesRouted = true; break;
                case dDecay:      target = &live.decay; envelopesRouted = true; break;
                case dSustain:    target = &live.sustain; envelopesRouted = true; break;
                case dRelease:    target = &live.release; envelopesRouted = true; break;
                case dVelocity:   target = &live.velTrack; break;
                case dVolume:     target = &live.volume; break;
                case dChorusMix:  target = &live.chorusMix; break;
                case dPhaserMix:  target = &live.phaserMix; break;
                case dWahFreq:    target = &live.wahFreq; break;
                case dDelayMix:   target = &live.delayMix; break;
                case dReverbMix:  target = &live.reverbMix; break;
                default: break;
            }
            if (target != nullptr)
            {
                const auto& spec = destinations[d];
                *target = fromTravel (spec, toTravel (spec, *target) + offset);
            }
        }

        // the effects switched off by their lamps
        if (! on (Params::eChorus)) live.chorusMix = 0.0f;
        if (! on (Params::ePhaser)) live.phaserMix = 0.0f;
        if (! on (Params::eWah))    live.wahMix = 0.0f;
        if (! on (Params::eVowel))  live.vowelMix = 0.0f;
        if (! on (Params::eDelay))  live.delayMix = 0.0f;
        if (! on (Params::eReverb)) live.reverbMix = 0.0f;
        live.gate = on (Params::eVowel) && p.vowelGate.load() > 0.0f && (p.gateSteps.load() & 0xffff) != 0xffff;

        // the vibration: its own sine (while its lamp is on); the mod wheel adds up to 50 cents of
        // vibrato always
        const bool vibOn = on (Params::eVibration);
        const double vib = std::sin (juce::MathConstants<double>::twoPi * vibPhase);
        vibPhase += (double) juce::jlimit (0.1f, 20.0f, p.vibRate.load()) * samples / sampleRate;
        vibPhase -= std::floor (vibPhase);
        vibSemis = (float) (((vibOn ? p.vibrato.load() : 0.0f) + 50.0 * modWheel) * vib / 100.0);
        tremGain = vibOn ? 1.0f - juce::jlimit (0.0f, 1.0f, p.tremolo.load()) * 0.5f * (float) (1.0 - vib) : 1.0f;

        // the unison's stack, as Cayman builds it: the inner copies closer to the middle, each with
        // its place across the stereo
        uniCount = juce::jlimit (1, maxUnison, p.unison.load());
        {
            const float detune = juce::jlimit (0.0f, 100.0f, p.unisonDetune.load());
            const float spread = juce::jlimit (0.0f, 1.0f, p.unisonSpread.load());
            for (int u = 0; u < maxUnison; ++u)
            {
                const float t = uniCount > 1 && u < uniCount ? (float) u / (float) (uniCount - 1) - 0.5f : 0.0f;
                const float bent = std::copysign (0.5f * std::pow (std::abs (t * 2.0f), 1.5f), t);
                const float pan = (t * 2.0f * spread + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
                uniRatio[(size_t) u] = std::exp2 (bent * detune / 1200.0f);
                uniPanL[(size_t) u] = uniCount > 1 ? std::cos (pan) * 1.41421356f : 1.0f;
                uniPanR[(size_t) u] = uniCount > 1 ? std::sin (pan) * 1.41421356f : 1.0f;
            }
            uniNorm = 1.0f / std::sqrt ((float) uniCount);
        }

        // the drive: Cayman's warm curve (all the way wet from 20 %), its gain up to 41 times
        {
            const float d = juce::jlimit (0.0f, 1.0f, p.drive.load());
            driveGain = std::pow (41.0f, d * std::sqrt (d));
            driveComp = 1.0f / juce::jmax (0.1f, std::abs (caymanflt::softClip (driveGain)));
            driveWet = juce::jmin (1.0f, d * 5.0f);
            driveTrim = 1.0f / (1.0f + 3.0f * d);     // about the level it came in at, however hard it is pushed
        }
        heatNow = juce::jlimit (0.0f, 1.0f, p.heat.load());
        subNow = juce::jlimit (0.0f, 1.0f, p.subLevel.load());
    }

    void SamplerEngine::process (juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi, juce::AudioPlayHead* head)
    {
        const juce::SpinLock::ScopedTryLockType lock (instrumentLock);
        if (! lock.isLocked()) return;      // an instrument is being swapped in: one silent block

        if (panicRequested.exchange (false)) resetVoices();
        if (silenceRequested.exchange (false))
        {
            resetVoices();
            chorusFx.reset(); superChorus.reset(); phaserFx.reset(); wahFx.reset(); vowelFx.reset(); delayFx.reset(); reverbFx.reset();
            heatDc = {}; heatDcIn = {}; heatTone = {};
            gateLevel = 1.0f;
        }

        const Instrument* inst = instrument.get();
        if (inst != lastRendered)
        {
            resetVoices();
            lastRendered = inst;
            if (inst != nullptr) scanBpmLayers (*inst);
            else numBpmLayers = 0;
        }

        hostPlaying = false;
        if (head != nullptr)
            if (auto pos = head->getPosition())
            {
                if (auto bpm = pos->getBpm()) hostBpm = juce::jlimit (20.0, 999.0, *bpm);
                if (auto ppq = pos->getPpqPosition()) { hostPpq = *ppq; hostPlaying = pos->getIsPlaying(); }
            }

        const int numSamples = buffer.getNumSamples();
        updateControls (0);     // the knobs as they are now, for notes starting at the block's first sample
        if (inst == nullptr || inst->zones.empty())
        {
            voicesPlaying.store (0); bpmLayerPlaying.store (0);
            updateControls (numSamples);
            runEffects (buffer);      // the effects' tails ring on
            return;
        }

        const float target = juce::jmax (20.0f, params.loopSyncEnabled.load() && ! params.loopSyncToHost.load()
                                                    ? params.loopSyncTargetBPM.load() : (float) hostBpm);

        // BPM layers: new notes come from the layer captured nearest the tempo
        bpmLayer = 0;
        for (int i = 0; i < numBpmLayers; ++i)
            if (bpmLayer == 0 || std::abs ((float) bpmLayers[(size_t) i] - target) < std::abs ((float) bpmLayer - target))
                bpmLayer = bpmLayers[(size_t) i];
        bpmLayerPlaying.store (bpmLayer);

        if (params.loopSyncEnabled.load())
        {
            for (auto& v : voices)
                if (v.active && v.useStretcher && v.stretcher != nullptr && v.stretcher->active)
                    v.stretcher->updateRatio ((double) target / (double) juce::jmax (20.0f, v.origBpm));
        }

        // Sample-accurate MIDI; the matrix and the vibration move every controlStep samples
        auto renderTo = [&] (int from, int to)
        {
            while (from < to)
            {
                const int n = juce::jmin (controlStep, to - from);
                updateControls (n);
                for (auto& v : voices)
                    if (v.active)
                    {
                        if (envelopesRouted)
                            v.ampEnv.follow (live.attack, live.decay, live.sustain, live.release, sampleRate);
                        renderVoice (*inst, v, buffer, from, n);
                    }
                from += n;
            }
        };

        int pos = 0;
        for (const auto meta : midi)
        {
            const int at = juce::jlimit (0, numSamples, meta.samplePosition);
            if (at > pos) { renderTo (pos, at); pos = at; }
            handleMidi (*inst, meta.getMessage());
        }
        if (pos < numSamples) renderTo (pos, numSamples);

        int playing = 0;
        for (auto& v : voices) if (v.active) ++playing;
        voicesPlaying.store (playing);

        heatStage (buffer);
        runEffects (buffer);
    }

    // =========================================================================
    // The effects, after the voices (Cayman's order)
    // =========================================================================
    void SamplerEngine::runEffects (juce::AudioBuffer<float>& buffer)
    {
        auto& p = params;
        const int numSamples = buffer.getNumSamples();
        const double vowelBeats = noteBeats[juce::jlimit (0, numNotes - 1, p.vowelNote.load())];

        // The vowel's marker, in columns: from the song's beat while it plays, its own clock while it's stopped
        vowelPerSample = hostBpm / 60.0 / sampleRate / vowelBeats;
        vowelAt = hostPlaying ? hostPpq / vowelBeats : vowelClock;
        const double vowelEnd = vowelAt + numSamples * vowelPerSample;
        vowelClock = vowelEnd - 56.0 * std::floor (vowelEnd / 56.0);       // a whole lap of up (8) and of up-down (14)
        {
            const auto at = cayfx::VowelFilter::place (vowelClock, p.vowelUpDown.load());
            vowelShown.store (at.column + (at.down ? 1.0 - at.into : (double) at.into), std::memory_order_relaxed);
        }

        const bool any = live.chorusMix > 0.0f || live.phaserMix > 0.0f || live.wahMix > 0.0f || live.vowelMix > 0.0f
                         || live.gate || gateLevel < 0.9999f || live.delayMix > 0.0f || live.reverbMix > 0.0f
                         || (p.effectOn[Params::eReverb].load() && p.reverbDry.load() < 0.9999f)
                         || phaserOn || wahOn || vowelOn || delayOn || reverbOn;
        if (! any || buffer.getNumChannels() == 0) return;

        float* left = buffer.getWritePointer (0);
        if (buffer.getNumChannels() > 1)
        {
            effects (left, buffer.getWritePointer (1), numSamples);
            return;
        }
        // one side only: the effects in stereo through the spare, folded back
        for (int at = 0; at < numSamples; at += (int) spare.size())
        {
            const int count = juce::jmin (numSamples - at, (int) spare.size());
            auto* l = left + at;
            juce::FloatVectorOperations::copy (spare.data(), l, count);
            effects (l, spare.data(), count);
            for (int i = 0; i < count; ++i) l[i] = 0.5f * (l[i] + spare[(size_t) i]);
        }
    }

    void SamplerEngine::effects (float* left, float* right, int count) noexcept
    {
        auto& p = params;
        const double rate = sampleRate;

        if (live.chorusMix > 0.0f && p.chorusMode.load() == 1)
            superChorus.process (left, right, count, p.chorusRate.load(), p.chorusDepth.load(), p.chorusVoices.load(),
                                 p.chorusSpread.load(), live.chorusMix);
        else if (live.chorusMix > 0.0f)
            chorusFx.process (left, right, count, p.chorusRate.load(), p.chorusDepth.load(), live.chorusMix, rate);

        const float phaserRate01 = (juce::jlimit (0.05f, 4.0f, p.phaserRate.load()) - 0.05f) / (4.0f - 0.05f);
        if (live.phaserMix > 0.0f)
            phaserFx.process (left, right, count, phaserRate01, p.phaserDepth.load(), p.phaserFeedback.load(), live.phaserMix, rate);
        else if (phaserOn)
            phaserFx.reset();

        const float wahMix = live.wahMix;
        if (wahMix > 0.0f)
            wahFx.process (left, right, count, p.wahSens.load(), p.wahRate.load(), p.wahDepth.load(), live.wahFreq, p.wahQ.load(), wahMix, rate);
        else if (wahOn)
            wahFx.reset();

        const float vowelMix = live.vowelMix;
        if (vowelMix > 0.0f)
        {
            std::array<int, 8> columns;
            for (int i = 0; i < 8; ++i) columns[(size_t) i] = juce::jlimit (0, 4, p.vowelColumns[(size_t) i].load());
            vowelFx.process (left, right, count, vowelAt, vowelPerSample, columns, p.vowelJump.load(), p.vowelUpDown.load(), p.vowelRes.load(), vowelMix);
        }
        else if (vowelOn)
            vowelFx.reset();

        // The gate: 16 steps, two a column, under the vowel's marker. A closed step turns the sound
        // down by the gate's depth in 2 ms (and back up in 2 ms), so it chops without clicking.
        const bool upDown = p.vowelUpDown.load();
        const int steps = p.gateSteps.load() & 0xffff;
        const float gateDepth = juce::jlimit (0.0f, 1.0f, p.vowelGate.load());
        const bool gating = live.gate;
        if (gating || gateLevel < 0.9999f)
        {
            const auto speed = 1.0f - std::exp (-1.0f / (0.002f * (float) rate));
            for (int i = 0; i < count; ++i)
            {
                // two steps a column, played backwards on the way down
                const auto at = cayfx::VowelFilter::place (vowelAt + i * vowelPerSample, upDown);
                const int second = (at.into >= 0.5f) != at.down ? 1 : 0;
                const int step = at.column * 2 + second;
                const bool open = (steps >> step & 1) != 0 || ! gating;
                gateLevel += ((open ? 1.0f : 1.0f - gateDepth) - gateLevel) * speed;
                left[i] *= gateLevel;
                right[i] *= gateLevel;
            }
        }
        vowelAt += count * vowelPerSample;

        if (live.delayMix > 0.0f)
        {
            const double seconds = p.delaySync.load() ? delayBeats[juce::jlimit (0, numNotes - 1, p.delayNote.load())] * 60.0 / hostBpm
                                                      : (double) p.delayTime.load() / 1000.0;
            delayFx.process (left, right, count, (float) (juce::jlimit (0.001, 4.0, seconds) * rate),
                             juce::jlimit (0.0f, 0.95f, p.delayFeedback.load()), live.delayMix, p.delayTone.load());
        }
        else if (delayOn)
            delayFx.reset();

        // separate DRY and WET: the wet is added to the dry, and the dry has its own level
        const float reverbDry = p.effectOn[Params::eReverb].load (std::memory_order_relaxed) ? juce::jlimit (0.0f, 1.0f, p.reverbDry.load()) : 1.0f;
        reverbFx.setAlgorithm (p.reverbAlgo.load());
        if (live.reverbMix > 0.0f || reverbDry < 0.9999f)
            reverbFx.process (left, right, count, p.reverbSize.load(), p.reverbDamp.load(), live.reverbMix,
                              juce::jlimit (0.0f, 1.0f, p.reverbPre.load() / 200.0f), rate, reverbDry);
        else if (reverbOn)
            reverbFx.reset();

        phaserOn = live.phaserMix > 0.0f;
        wahOn = wahMix > 0.0f;
        vowelOn = vowelMix > 0.0f;
        delayOn = live.delayMix > 0.0f;
        reverbOn = live.reverbMix > 0.0f || reverbDry < 0.9999f;
    }

    // =========================================================================
    // The heat's output stage: a warm, lopsided saturation (as a valve would), the DC it leaves
    // taken off, and the top end softened, all deeper as the heat rises
    // =========================================================================
    void SamplerEngine::heatStage (juce::AudioBuffer<float>& buffer)
    {
        const float h = heatNow;
        if (h <= 0.0f)
        {
            if (heatOn) { heatDc = {}; heatDcIn = {}; heatTone = {}; heatOn = false; }
            return;
        }
        heatOn = true;
        const float k = 1.0f + 2.5f * h, bias = 0.25f * h;
        const float tb = std::tanh (k * bias), slope = k * (1.0f - tb * tb);     // small signals pass at their own level
        const float toneHz = 18000.0f * std::pow (0.45f, h);
        const float tone = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * toneHz / (float) sampleRate);
        const float dcPole = 1.0f - juce::MathConstants<float>::twoPi * 10.0f / (float) sampleRate;
        for (int c = 0; c < juce::jmin (2, buffer.getNumChannels()); ++c)
        {
            auto* d = buffer.getWritePointer (c);
            auto& dc = heatDc[(size_t) c];
            auto& dcIn = heatDcIn[(size_t) c];
            auto& lp = heatTone[(size_t) c];
            for (int i = 0; i < buffer.getNumSamples(); ++i)
            {
                const float x = d[i];
                const float warm = (std::tanh (k * (x + bias)) - tb) / slope;
                const float y = x + (warm - x) * h;
                const float o = y - dcIn + dcPole * dc;
                dcIn = y;
                dc = o;
                lp += (o - lp) * tone;
                d[i] = lp;
            }
        }
    }

    // =========================================================================
    void SamplerEngine::renderVoice (const Instrument& inst, Voice& v, juce::AudioBuffer<float>& out, int start, int num)
    {
        if (v.zone < 0 || v.zone >= (int) inst.zones.size()) { v.active = false; return; }
        const auto& z = inst.zones[(size_t) v.zone];
        const int len = z.audio.getNumSamples();
        const int ch = z.audio.getNumChannels();
        if (len < 2) { v.active = false; return; }

        const float* srcL = z.audio.getReadPointer (0);
        const float* srcR = ch > 1 ? z.audio.getReadPointer (1) : srcL;
        float* outL = out.getWritePointer (0);
        float* outR = out.getNumChannels() > 1 ? out.getWritePointer (1) : nullptr;

        auto& p = params;
        const float fCut = live.cutoff, fRes = live.resonance, fKt = live.keyTrack;
        const float fAmt = live.envAmount;
        const int fType = p.filterType.load();
        const float bendRange = p.pitchBendRange.load(), pEnvDepth = p.pitchEnvDepth.load();
        const float keyTrackRatio = std::abs (fKt) > 0.1f ? std::pow (2.0f, (float) (v.note - 60) * fKt / 1200.0f) : 1.0f;
        const float vt = juce::jlimit (0.0f, 1.0f, live.velTrack);
        const float velocityGain = (1.0f - vt) + vt * (float) v.velocity / 127.0f;


        // the heat: each note wanders a little in pitch, and has its own cutoff and level
        const float heat = heatNow;
        float heatCents = 0.0f, heatCut = 1.0f, heatLevel = 1.0f;
        if (heat > 0.0f)
        {
            if (random.nextFloat() < 0.003f) v.driftTarget = random.nextFloat() * 2.0f - 1.0f;
            v.drift += (v.driftTarget - v.drift) * 0.005f;
            heatCents = v.drift * heat * 7.0f;
            heatCut = std::exp2 (v.noteCut * heat * 0.15f);
            heatLevel = juce::Decibels::decibelsToGain (v.noteLevel * heat * 0.8f);
        }
        const float master = live.volume * tremGain * heatLevel;

        const bool filterOn = fCut < 19999.0f || fRes > 0.01f || std::abs (fAmt) > 0.001f
                              || fType != Params::LowPass;
        if (filterOn)
        {
            v.filterL.setType (fType);
            v.filterR.setType (fType);
        }

        // the unison (not with loop sync, whose stretcher plays the one copy): copies newly asked for
        // start where the note is now
        const int copies = v.useStretcher ? 1 : uniCount;
        for (; v.uniLive < copies; ++v.uniLive)
            v.uniPos[(size_t) v.uniLive] = v.playPosition;
        v.uniLive = copies;

        const float sub = subNow * 0.5f;
        const double subHz = 0.5 * 440.0 * std::exp2 ((z.keycenter - 69) / 12.0);    // an octave under the note
        const bool driving = driveWet > 0.0f;
        auto drive = [this] (float x)
        {
            const float in = x * 0.5f;
            const float y = caymanflt::softClip (in * driveGain) * driveComp;
            return 2.0f * (in + (y - in) * driveWet) * driveTrim;
        };

        for (int i = start; i < start + num; ++i)
        {
            if (v.portaActive)
            {
                const double diff = v.targetPitch - v.currentPitch;
                if (std::abs (diff) < v.portaRate * 1.5) { v.currentPitch = v.targetPitch; v.portaActive = false; }
                else v.currentPitch += (diff > 0 ? 1.0 : -1.0) * v.portaRate;
            }

            const float ampLevel = v.ampEnv.process();
            const float filtLevel = v.filtEnv.process();
            const float pitchEnvLevel = v.pitchEnv.process();
            if (! v.ampEnv.isActive()) { v.active = false; return; }

            double semis = v.currentPitch + (double) vibSemis + (double) heatCents / 100.0;
            if (std::abs (pitchBend) > 0.001f) semis += (double) pitchBend * bendRange;
            if (std::abs (pEnvDepth) > 0.01f)  semis += (double) pitchEnvLevel * pEnvDepth;

            float sL = 0.0f, sR = 0.0f;
            if (v.useStretcher && v.stretcher != nullptr && v.stretcher->active)
            {
                while (v.stretcher->available < v.stretcher->hopSynthesis * 2)
                    v.stretcher->writeGrain (srcL, srcR, (int) v.stretcher->srcLength, ch);
                v.stretcher->readSample (sL, sR);
            }
            else
            {
                const double ratio = std::pow (2.0, semis / 12.0) * v.sourceRate / sampleRate;
                // the first copy is the note itself (and the slowest, so the last to end)
                for (int u = 0; u < copies; ++u)
                {
                    double& pos = u == 0 ? v.playPosition : v.uniPos[(size_t) u];
                    if (pos < 0.0) continue;
                    auto p0 = (juce::int64) pos;
                    if (p0 >= len - 1)
                    {
                        if (! v.looping)
                        {
                            if (u == 0) { v.active = false; return; }
                            pos = -1.0;
                            continue;
                        }
                        pos = (double) v.loopStart;
                        p0 = v.loopStart;
                    }
                    const float frac = (float) (pos - (double) p0);
                    const float l = srcL[p0] + (srcL[p0 + 1] - srcL[p0]) * frac;
                    const float r = srcR[p0] + (srcR[p0 + 1] - srcR[p0]) * frac;
                    sL += l * uniPanL[(size_t) u];
                    sR += r * uniPanR[(size_t) u];

                    pos += ratio * (double) uniRatio[(size_t) u];
                    if (v.looping && pos >= (double) v.loopEnd)
                        pos = (double) v.loopStart + (pos - (double) v.loopEnd);
                }
                if (copies > 1) { sL *= uniNorm; sR *= uniNorm; }
            }

            if (sub > 0.0f)
            {
                const float s = sub * (float) std::sin (juce::MathConstants<double>::twoPi * v.subPhase);
                v.subPhase += subHz * std::exp2 (semis / 12.0) / sampleRate;
                v.subPhase -= std::floor (v.subPhase);
                sL += s;
                sR += s;
            }
            if (driving) { sL = drive (sL); sR = drive (sR); }

            const float gain = velocityGain * v.zoneGain * ampLevel * master;

            if (filterOn)
            {
                // Cayman's filters are set every few samples, not every one
                if (--v.filterCountdown <= 0)
                {
                    v.filterCountdown = 8;
                    float cutoff = fCut * keyTrackRatio;
                    if (std::abs (fAmt) > 0.001f) cutoff += filtLevel * fAmt * 10000.0f;
                    cutoff = juce::jlimit (20.0f, 20000.0f, cutoff * heatCut);
                    v.filterL.setParams (cutoff, fRes);
                    v.filterR.setParams (cutoff, fRes);
                }
                sL = v.filterL.process (sL);
                sR = v.filterR.process (sR);
            }

            outL[i] += sL * gain;
            if (outR != nullptr) outR[i] += sR * gain;
        }
    }
}
