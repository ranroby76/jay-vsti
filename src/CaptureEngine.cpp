// Jay - capture of the hosted slots
#include "CaptureEngine.h"

namespace jay
{
    // =========================================================================
    // Settings
    // =========================================================================
    CaptureSettings::CaptureSettings()
    {
        for (int n = 36; n <= 96; n += 3) keys.insert (n);
    }

    std::vector<VelRange> evenLayers (int n)
    {
        n = juce::jlimit (1, 8, n);
        std::vector<VelRange> out;
        for (int l = 0; l < n; ++l)
            out.push_back ({ l == 0 ? 1 : juce::roundToInt (127.0 * l / n) + 1, juce::roundToInt (127.0 * (l + 1) / n) });
        return out;
    }

    namespace
    {
        juce::String layersToString (const std::vector<VelRange>& v)
        {
            juce::StringArray s;
            for (auto& l : v) s.add (juce::String (l.lo) + "-" + juce::String (l.hi));
            return s.joinIntoString (",");
        }

        std::vector<VelRange> layersFromString (const juce::String& text)
        {
            std::vector<VelRange> v;
            for (auto& t : juce::StringArray::fromTokens (text, ",", ""))
            {
                const int lo = juce::jlimit (1, 127, t.upToFirstOccurrenceOf ("-", false, false).getIntValue());
                const int hi = juce::jlimit (1, 127, t.fromFirstOccurrenceOf ("-", false, false).getIntValue());
                if (t.containsChar ('-')) v.push_back ({ juce::jmin (lo, hi), juce::jmax (lo, hi) });
            }
            if (v.empty()) v.push_back ({ 1, 127 });
            return v;
        }
    }

    juce::ValueTree CaptureSettings::save() const
    {
        juce::ValueTree vt ("Capture");
        vt.setProperty ("name", name, nullptr);

        juce::StringArray k;
        for (int n : keys) k.add (juce::String (n));
        vt.setProperty ("keys", k.joinIntoString (","), nullptr);
        juce::StringArray b;
        for (auto [i, key] : boundaries) b.add (juce::String (i) + ":" + juce::String (key));
        vt.setProperty ("boundaries", b.joinIntoString (","), nullptr);

        vt.setProperty ("velocityLayers", velocityLayers, nullptr);
        vt.setProperty ("velLayers", layersToString (globalLayers()), nullptr);
        vt.setProperty ("roundRobins", roundRobins, nullptr);
        vt.setProperty ("bpmLayers", bpmLayers, nullptr);
        vt.setProperty ("durationInBars", durationInBars, nullptr);
        vt.setProperty ("holdSec", (double) holdSec, nullptr);
        vt.setProperty ("bars", (double) bars, nullptr);
        vt.setProperty ("timeSigNum", timeSigNum, nullptr);
        vt.setProperty ("timeSigDen", timeSigDen, nullptr);
        vt.setProperty ("useHostTempo", useHostTempo, nullptr);
        vt.setProperty ("bpm", (double) bpm, nullptr);
        vt.setProperty ("channels", channels, nullptr);
        vt.setProperty ("speed", speed, nullptr);
        vt.setProperty ("maxTailSec", (double) maxTailSec, nullptr);
        vt.setProperty ("thresholdDb", (double) thresholdDb, nullptr);
        vt.setProperty ("midiChannel", midiChannel, nullptr);
        vt.setProperty ("noKeyRanges", noKeyRanges, nullptr);
        vt.setProperty ("fillGaps", fillGaps, nullptr);
        vt.setProperty ("normalize", normalize, nullptr);
        vt.setProperty ("trimStart", trimStart, nullptr);
        vt.setProperty ("autoLoop", autoLoop, nullptr);
        vt.setProperty ("unloadAfter", unloadAfter, nullptr);
        vt.setProperty ("saveToFolder", saveToFolder, nullptr);

        for (auto& [key, o] : overrides)
        {
            if (! o.any()) continue;
            juce::ValueTree kt ("Key");
            kt.setProperty ("note", key, nullptr);
            kt.setProperty ("customVel", o.customVel, nullptr);
            kt.setProperty ("layers", layersToString (o.layers), nullptr);
            kt.setProperty ("customDur", o.customDur, nullptr);
            kt.setProperty ("durInBars", o.durInBars, nullptr);
            kt.setProperty ("durSec", (double) o.durSec, nullptr);
            kt.setProperty ("durBars", (double) o.durBars, nullptr);
            kt.setProperty ("customShift", o.customShift, nullptr);
            kt.setProperty ("shift", o.shift, nullptr);
            kt.setProperty ("name", o.name, nullptr);
            vt.appendChild (kt, nullptr);
        }
        return vt;
    }

    void CaptureSettings::load (const juce::ValueTree& vt)
    {
        *this = CaptureSettings();
        if (! vt.isValid()) return;
        const CaptureSettings d;
        name = vt.getProperty ("name", d.name).toString();

        if (vt.hasProperty ("keys"))
        {
            keys.clear();
            for (auto& t : juce::StringArray::fromTokens (vt.getProperty ("keys").toString(), ",", ""))
                if (t.trim().isNotEmpty()) keys.insert (juce::jlimit (0, 127, t.getIntValue()));
        }
        else if (vt.hasProperty ("lowNote"))   // Jay 0.1 projects
        {
            keys.clear();
            const int lo = vt.getProperty ("lowNote", 36), hi = vt.getProperty ("highNote", 96);
            const int st = juce::jmax (1, (int) vt.getProperty ("step", 3));
            for (int n = juce::jmin (lo, hi); n <= juce::jmax (lo, hi); n += st) keys.insert (n);
        }
        for (auto& t : juce::StringArray::fromTokens (vt.getProperty ("boundaries").toString(), ",", ""))
            if (t.containsChar (':'))
                boundaries[t.upToFirstOccurrenceOf (":", false, false).getIntValue()]
                    = juce::jlimit (0, 127, t.fromFirstOccurrenceOf (":", false, false).getIntValue());

        velocityLayers = juce::jlimit (1, 8, (int) vt.getProperty ("velocityLayers", d.velocityLayers));
        velLayers = vt.hasProperty ("velLayers") ? layersFromString (vt.getProperty ("velLayers").toString()) : evenLayers (velocityLayers);
        roundRobins = juce::jlimit (1, 4, (int) vt.getProperty ("roundRobins", d.roundRobins));
        bpmLayers = vt.getProperty ("bpmLayers", d.bpmLayers).toString();
        durationInBars = vt.getProperty ("durationInBars", (int) vt.getProperty ("mode", 0) == 2);
        holdSec = (float) (double) vt.getProperty ("holdSec", (double) d.holdSec);
        bars = (float) (double) vt.getProperty ("bars", (double) d.bars);
        timeSigNum = juce::jlimit (1, 16, (int) vt.getProperty ("timeSigNum", d.timeSigNum));
        timeSigDen = juce::jlimit (1, 32, (int) vt.getProperty ("timeSigDen", d.timeSigDen));
        useHostTempo = vt.getProperty ("useHostTempo", d.useHostTempo);
        bpm = (float) (double) vt.getProperty ("bpm", (double) d.bpm);
        channels = juce::jlimit (0, 2, (int) vt.getProperty ("channels", d.channels));
        speed = juce::jlimit (0, 1, (int) vt.getProperty ("speed", d.speed));
        maxTailSec = (float) (double) vt.getProperty ("maxTailSec", (double) d.maxTailSec);
        thresholdDb = (float) (double) vt.getProperty ("thresholdDb", (double) d.thresholdDb);
        midiChannel = juce::jlimit (1, 16, (int) vt.getProperty ("midiChannel", d.midiChannel));
        noKeyRanges = vt.getProperty ("noKeyRanges", (int) vt.getProperty ("mode", 0) == 1);
        fillGaps = vt.getProperty ("fillGaps", d.fillGaps);
        normalize = vt.getProperty ("normalize", d.normalize);
        trimStart = vt.getProperty ("trimStart", d.trimStart);
        autoLoop = vt.getProperty ("autoLoop", d.autoLoop);
        unloadAfter = vt.getProperty ("unloadAfter", d.unloadAfter);
        saveToFolder = vt.getProperty ("saveToFolder", d.saveToFolder);

        for (auto kt : vt)
        {
            if (! kt.hasType ("Key")) continue;
            KeyOverride o;
            o.customVel = kt.getProperty ("customVel", false);
            o.layers = layersFromString (kt.getProperty ("layers").toString());
            o.customDur = kt.getProperty ("customDur", false);
            o.durInBars = kt.getProperty ("durInBars", false);
            o.durSec = (float) (double) kt.getProperty ("durSec", 3.0);
            o.durBars = (float) (double) kt.getProperty ("durBars", 1.0);
            o.customShift = kt.getProperty ("customShift", false);
            o.shift = juce::jlimit (-48, 48, (int) kt.getProperty ("shift", 0));
            o.name = kt.getProperty ("name").toString();
            overrides[juce::jlimit (0, 127, (int) kt.getProperty ("note", 60))] = o;
        }
    }

    std::vector<int> CaptureSettings::parsedBpmLayers() const
    {
        std::set<int> s;
        for (auto& t : juce::StringArray::fromTokens (bpmLayers, ", ;", ""))
            if (t.trim().getIntValue() > 0) s.insert (juce::jlimit (20, 300, t.trim().getIntValue()));
        return { s.begin(), s.end() };
    }

    std::vector<VelRange> CaptureSettings::layersFor (int key) const
    {
        if (auto it = overrides.find (key); it != overrides.end() && it->second.customVel && ! it->second.layers.empty())
            return it->second.layers;
        return globalLayers();
    }

    std::vector<VelRange> CaptureSettings::globalLayers() const
    {
        if ((int) velLayers.size() == juce::jlimit (1, 8, velocityLayers)) return velLayers;
        return evenLayers (velocityLayers);
    }

    void CaptureSettings::setGlobalLayers (std::vector<VelRange> v)
    {
        if (v.empty()) v.push_back ({ 1, 127 });
        if (v.size() > 8) v.resize (8);
        for (auto& l : v) l = { juce::jlimit (1, 127, juce::jmin (l.lo, l.hi)), juce::jlimit (1, 127, juce::jmax (l.lo, l.hi)) };
        velLayers = std::move (v);
        velocityLayers = (int) velLayers.size();
    }

    bool CaptureSettings::globalLayersEven() const
    {
        const auto g = globalLayers(), e = evenLayers ((int) g.size());
        for (size_t i = 0; i < g.size(); ++i)
            if (g[i].lo != e[i].lo || g[i].hi != e[i].hi) return false;
        return true;
    }

    double CaptureSettings::secondsFor (int key, double tempo) const
    {
        const double barSec = 60.0 / juce::jmax (20.0, tempo) * beatsPerBar();
        if (auto it = overrides.find (key); it != overrides.end() && it->second.customDur)
            return it->second.durInBars ? it->second.durBars * barSec : (double) it->second.durSec;
        return durationInBars ? bars * barSec : (double) holdSec;
    }

    int CaptureSettings::shiftFor (int key) const
    {
        if (auto it = overrides.find (key); it != overrides.end() && it->second.customShift)
            return it->second.shift;
        return 0;
    }

    void CaptureSettings::setKeys (const std::set<int>& k)
    {
        if (k == keys) return;
        keys = k;
        for (auto it = overrides.begin(); it != overrides.end();)
            it = keys.count (it->first) ? std::next (it) : overrides.erase (it);
        boundaries.clear();   // the zones have changed
    }

    // =========================================================================
    // Zones (Sampler Arena's rule: a sample covers up to 3 keys below its own
    // key and up to the next sample's zone; dragged edges win)
    // =========================================================================
    std::vector<KeyZone> calculateZones (const CaptureSettings& s)
    {
        std::set<int> rootSet;
        for (int k : s.keys) rootSet.insert (juce::jlimit (0, 127, k + s.shiftFor (k)));
        std::vector<KeyZone> z;
        for (int r : rootSet) z.push_back ({ r, r, r });
        if (z.empty() || s.noKeyRanges) return z;

        const size_t n = z.size();
        for (size_t i = 1; i < n; ++i)
        {
            z[i].lo = juce::jmax (z[i - 1].root + 1, z[i].root - 3);
            z[i - 1].hi = z[i].lo - 1;
        }
        z.front().lo = s.fillGaps ? 0 : z.front().root;
        z.back().hi = s.fillGaps ? 127 : z.back().root;

        for (auto [idx, key] : s.boundaries)
        {
            if (idx == 0)       z.front().lo = juce::jlimit (0, z.front().root, key);
            else if (idx == -1) z.back().hi = juce::jlimit (z.back().root, 127, key);
            else if (idx > 0 && (size_t) idx < n)
            {
                const int lo = juce::jlimit (z[(size_t) idx - 1].root + 1, z[(size_t) idx].root, key);
                z[(size_t) idx].lo = lo;
                z[(size_t) idx - 1].hi = lo - 1;
            }
        }
        return z;
    }

    // =========================================================================
    // Takes
    // =========================================================================
    std::vector<Take> buildTakes (const CaptureSettings& s, double synthBpm, juce::String& error)
    {
        std::vector<Take> takes;
        if (s.keys.empty()) { error = "Choose the keys to sample on the keyboard (Keys tab)."; return takes; }

        auto bpms = s.parsedBpmLayers();
        const bool layered = ! bpms.empty();
        if (! layered) bpms.push_back (juce::roundToInt (synthBpm));
        const int rr = juce::jlimit (1, 4, s.roundRobins);

        for (int b : bpms)
            for (int key : s.keys)
            {
                const auto it = s.overrides.find (key);
                const juce::String keyName = it != s.overrides.end() ? it->second.name.trim() : juce::String();
                for (auto& l : s.layersFor (key))
                    for (int r = 0; r < rr; ++r)
                    {
                        Take t;
                        t.note = key;
                        t.root = juce::jlimit (0, 127, key + s.shiftFor (key));
                        t.lovel = l.lo;
                        t.hivel = l.hi;
                        t.velocity = juce::jlimit (1, 127, l.hi);
                        t.rr = r;
                        t.holdSec = (float) s.secondsFor (key, layered ? (double) b : synthBpm);
                        t.bpm = layered ? b : 0;
                        t.name = keyName;
                        takes.push_back (t);
                    }
            }

        if (takes.size() > 2000) { error = "That is " + juce::String ((int) takes.size()) + " samples - 2000 is the most."; takes.clear(); }
        return takes;
    }

    double estimateSeconds (const CaptureSettings& s, double bpm)
    {
        juce::String err;
        double secs = 0.0;
        for (auto& t : buildTakes (s, bpm, err)) secs += t.holdSec + s.maxTailSec;
        return secs;
    }

    // =========================================================================
    // Samples folder
    // =========================================================================
    namespace
    {
        juce::File samplesFolderFile()
        {
            return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                       .getChildFile ("Fanan").getChildFile ("Jay").getChildFile ("samples folder.txt");
        }
    }

    juce::File samplesFolder()
    {
        if (samplesFolderFile().existsAsFile())
        {
            const juce::File f (samplesFolderFile().loadFileAsString().trim());
            if (f.getFullPathName().isNotEmpty() && (f.isDirectory() || f.createDirectory().wasOk())) return f;
        }
        auto d = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                     .getChildFile ("Fanan").getChildFile ("Jay").getChildFile ("Samples");
        d.createDirectory();
        return d;
    }

    void setSamplesFolder (const juce::File& f)
    {
        samplesFolderFile().getParentDirectory().createDirectory();
        samplesFolderFile().replaceWithText (f.getFullPathName());
    }

    juce::File uniqueFileIn (const juce::File& folder, const juce::String& name, const juce::String& ext)
    {
        const auto base = fileSafe (name.isNotEmpty() ? name : juce::String ("Captured"));
        auto f = folder.getChildFile (base + ext);
        for (int i = 2; f.exists() && i < 10000; ++i) f = folder.getChildFile (base + " " + juce::String (i) + ext);
        return f;
    }

    // =========================================================================
    // Capture presets
    // =========================================================================
    namespace
    {
        juce::File presetsFolderFile()
        {
            return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                       .getChildFile ("Fanan").getChildFile ("Jay").getChildFile ("capture presets folder.txt");
        }
    }

    juce::File capturePresetsFolder()
    {
        if (presetsFolderFile().existsAsFile())
        {
            const juce::File f (presetsFolderFile().loadFileAsString().trim());
            if (f.getFullPathName().isNotEmpty() && f.isDirectory()) return f;
        }
        auto d = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                     .getChildFile ("Fanan").getChildFile ("Jay").getChildFile ("Capture Presets");
        d.createDirectory();
        return d;
    }

    void setCapturePresetsFolder (const juce::File& f)
    {
        presetsFolderFile().getParentDirectory().createDirectory();
        presetsFolderFile().replaceWithText (f.getFullPathName());
    }

    bool saveCapturePreset (const CaptureSettings& s, const juce::File& file, juce::String& error)
    {
        juce::ValueTree root ("JayCapturePreset");
        root.setProperty ("version", 1, nullptr);
        root.appendChild (s.save(), nullptr);
        const auto xml = root.createXml();
        if (xml == nullptr || ! xml->writeTo (file))
        {
            error = "Could not write " + file.getFullPathName();
            return false;
        }
        return true;
    }

    bool loadCapturePreset (CaptureSettings& s, const juce::File& file, juce::String& error)
    {
        const auto xml = juce::XmlDocument::parse (file);
        const auto root = xml != nullptr ? juce::ValueTree::fromXml (*xml) : juce::ValueTree();
        const auto vt = root.hasType ("JayCapturePreset") ? root.getChildWithName ("Capture") : juce::ValueTree();
        if (! vt.isValid())
        {
            error = file.getFileName() + " is not a Jay capture preset";
            return false;
        }
        const auto name = s.name;
        s.load (vt);
        s.name = name;
        return true;
    }

    // =========================================================================
    // The synths' clock during a capture
    // =========================================================================
    struct CaptureEngine::Player final : public juce::AudioPlayHead
    {
        double bpm = 120.0, sampleRate = 44100.0;
        int num = 4, den = 4;
        juce::int64 position = 0;

        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo p;
            const double secs = (double) position / sampleRate;
            const double ppq = secs * bpm / 60.0;
            const double qPerBar = num * 4.0 / juce::jmax (1, den);
            p.setBpm (bpm);
            p.setTimeSignature (TimeSignature { num, den });
            p.setTimeInSamples (position);
            p.setTimeInSeconds (secs);
            p.setPpqPosition (ppq);
            p.setPpqPositionOfLastBarStart (std::floor (ppq / qPerBar) * qPerBar);
            p.setBarCount ((juce::int64) std::floor (ppq / qPerBar));
            p.setIsPlaying (true);
            p.setIsRecording (false);
            p.setIsLooping (false);
            return p;
        }
    };

    // =========================================================================
    // Engine
    // =========================================================================
    CaptureEngine::CaptureEngine (SlotRack& r) : juce::Thread ("Jay capture"), rack (r) {}

    CaptureEngine::~CaptureEngine()
    {
        alive.reset();
        stopThread (15000);
    }

    bool CaptureEngine::start (const CaptureSettings& s, double hostBpm, juce::String& error)
    {
        if (isThreadRunning()) { error = "A capture is already running."; return false; }

        slotIndices.clear();
        for (int i = 0; i < SlotRack::numSlots; ++i)
        {
            auto& sl = rack.slot (i);
            if (sl.isLoaded() && ! sl.muted.load()) slotIndices.push_back (i);
            if (sl.loading.load()) { error = "Wait until slot " + juce::String (i + 1) + " has loaded."; return false; }
        }
        if (slotIndices.empty()) { error = "Load a synth into a slot (and leave it unmuted) first."; return false; }

        settings = s;
        bpm = s.useHostTempo && hostBpm > 0 ? hostBpm : (double) s.bpm;
        takes = buildTakes (settings, bpm, error);
        if (takes.empty()) return false;

        done.store (0);
        total.store ((int) takes.size());
        curNote.store (-1);
        if (settings.speed == CaptureSettings::turbo)
            rack.closeAllEditors();     // their windows would freeze while the synths render offline
        rack.setCaptureActive (true);
        startThread (juce::Thread::Priority::high);
        return true;
    }

    void CaptureEngine::cancel()
    {
        signalThreadShouldExit();
    }

    void CaptureEngine::finish (std::shared_ptr<Instrument> inst, const juce::String& message)
    {
        juce::MessageManager::callAsync ([this, inst, message, a = std::weak_ptr<bool> (alive)]
        {
            if (a.expired()) return;
            if (onFinished) onFinished (inst, message);
        });
    }

    namespace
    {
        float peakOf (const juce::AudioBuffer<float>& b, int start, int num)
        {
            float p = 0.0f;
            for (int c = 0; c < b.getNumChannels(); ++c)
                p = juce::jmax (p, b.getMagnitude (c, start, num));
            return p;
        }

        int risingZeroCrossingNear (const float* x, int len, int centre, int radius)
        {
            for (int d = 0; d < radius; ++d)
            {
                for (int sgn : { 1, -1 })
                {
                    const int i = centre + sgn * d;
                    if (i > 0 && i < len && x[i - 1] < 0.0f && x[i] >= 0.0f) return i;
                }
            }
            return juce::jlimit (1, len - 1, centre);
        }

        // Crossfaded sustain loop between the attack and the note-off
        bool makeLoop (Zone& z, int holdEnd, double sr)
        {
            auto& a = z.audio;
            const int len = a.getNumSamples();
            holdEnd = juce::jmin (holdEnd, len);
            if (holdEnd < (int) (sr * 0.6)) return false;

            const float* mono = a.getReadPointer (0);
            int le = risingZeroCrossingNear (mono, holdEnd, (int) (holdEnd * 0.92), (int) (sr * 0.02));
            int ls = risingZeroCrossingNear (mono, holdEnd, (int) (holdEnd * 0.45), (int) (sr * 0.02));
            if (le - ls < (int) (sr * 0.1)) return false;

            const int xf = juce::jmin ((int) (sr * 0.08), (le - ls) / 3, ls);
            if (xf < 16) return false;

            for (int c = 0; c < a.getNumChannels(); ++c)
            {
                auto* d = a.getWritePointer (c);
                for (int k = 0; k < xf; ++k)
                {
                    // Equal-gain: both ends are the same note (correlated), so this keeps
                    // the level and never peaks above the original material.
                    const float gIn = (float) k / (float) xf;
                    d[le - xf + k] = d[le - xf + k] * (1.0f - gIn) + d[ls - xf + k] * gIn;
                }
            }
            z.loop = true;
            z.loopStart = ls;
            z.loopEnd = le;
            return true;
        }

        // Stereo -> the chosen channel layout
        void applyChannels (juce::AudioBuffer<float>& a, int mode)
        {
            if (mode == CaptureSettings::stereo || a.getNumChannels() < 2) return;
            juce::AudioBuffer<float> m (1, a.getNumSamples());
            if (mode == CaptureSettings::monoLeft)
                m.copyFrom (0, 0, a, 0, 0, a.getNumSamples());
            else
            {
                m.copyFrom (0, 0, a, 0, 0, a.getNumSamples());
                m.applyGain (0.5f);
                m.addFrom (0, 0, a, 1, 0, a.getNumSamples(), 0.5f);
            }
            a = std::move (m);
        }
    }

    void CaptureEngine::run()
    {
        const double sr = rack.getSampleRate();
        const bool realTime = settings.speed == CaptureSettings::realTime;
        Player head;
        head.bpm = bpm;
        head.sampleRate = sr;
        head.num = settings.timeSigNum;
        head.den = settings.timeSigDen;

        // ---- Take the participating synths away from the live audio -------------
        std::vector<HostSlot*> parts;
        for (int i : slotIndices) parts.push_back (&rack.slot (i));
        for (auto* s : parts) s->lock.enter();

        int block = rack.getMaxBlock();
        for (auto* s : parts)
        {
            rack.prepareSlotBuffers (*s);
            block = juce::jmin (block, s->scratch.getNumSamples());
            s->plugin->setNonRealtime (! realTime);
            s->plugin->setPlayHead (&head);
            s->plugin->reset();
        }
        block = juce::jlimit (32, 2048, block);

        // Real-time: never run ahead of the clock
        const double startMs = juce::Time::getMillisecondCounterHiRes();
        juce::int64 rendered = 0;
        auto pace = [&] (int n)
        {
            rendered += n;
            if (! realTime) return;
            const double due = startMs + (double) rendered * 1000.0 / sr;
            while (! threadShouldExit())
            {
                const double wait = due - juce::Time::getMillisecondCounterHiRes();
                if (wait <= 0.5) break;
                juce::Thread::sleep (juce::jmin (20, (int) wait));
            }
        };

        const int channel = settings.midiChannel;
        const float thresh = juce::Decibels::decibelsToGain (settings.thresholdDb);
        int maxLatency = 0;
        for (auto* s : parts) maxLatency = juce::jmax (maxLatency, s->latency());

        juce::MidiBuffer midi;
        midi.ensureSize (2048);

        auto renderBlock = [&] (int n, std::vector<juce::AudioBuffer<float>>* rec, int recPos, bool noteOn, int note, int vel, int offAt)
        {
            for (size_t k = 0; k < parts.size(); ++k)
            {
                auto& p = *parts[k]->plugin;
                midi.clear();
                if (noteOn) midi.addEvent (juce::MidiMessage::noteOn (channel, note, (juce::uint8) vel), 0);
                if (offAt >= 0) midi.addEvent (juce::MidiMessage::noteOff (channel, note), offAt);

                const int ch = juce::jmax (p.getTotalNumInputChannels(), p.getTotalNumOutputChannels());
                juce::AudioBuffer<float> view (parts[k]->scratch.getArrayOfWritePointers(), juce::jmax (1, ch), n);
                view.clear();
                p.processBlock (view, midi);

                if (rec != nullptr && p.getTotalNumOutputChannels() > 0)
                {
                    auto& r = (*rec)[k];
                    r.copyFrom (0, recPos, view, 0, 0, n);
                    r.copyFrom (1, recPos, view, p.getTotalNumOutputChannels() > 1 ? 1 : 0, 0, n);
                }
            }
            pace (n);
        };

        // Lets the synths fall silent: all notes off, then render until quiet
        auto settle = [&]
        {
            for (auto* s : parts)
            {
                midi.clear();
                midi.addEvent (juce::MidiMessage::allNotesOff (channel), 0);
                midi.addEvent (juce::MidiMessage::allSoundOff (channel), 0);
                auto& p = *s->plugin;
                const int ch = juce::jmax (1, p.getTotalNumInputChannels(), p.getTotalNumOutputChannels());
                juce::AudioBuffer<float> view (s->scratch.getArrayOfWritePointers(), ch, block);
                view.clear();
                p.processBlock (view, midi);
            }
            pace (block);
            int quiet = 0;
            for (int pos = 0; pos < (int) (sr * 3.0) && ! threadShouldExit(); pos += block)
            {
                float peak = 0.0f;
                for (auto* s : parts)
                {
                    auto& p = *s->plugin;
                    const int ch = juce::jmax (1, p.getTotalNumInputChannels(), p.getTotalNumOutputChannels());
                    juce::AudioBuffer<float> view (s->scratch.getArrayOfWritePointers(), ch, block);
                    view.clear();
                    midi.clear();
                    p.processBlock (view, midi);
                    peak = juce::jmax (peak, peakOf (view, 0, block));
                }
                pace (block);
                quiet = peak < thresh * 0.5f ? quiet + block : 0;
                if (quiet >= (int) (sr * 0.05)) break;
                head.position += block;
            }
        };

        // ---- Render every take ----------------------------------------------------
        struct Rendered { Take take; juce::AudioBuffer<float> audio; int holdEnd = 0; };
        std::vector<Rendered> results;
        results.reserve (takes.size());
        juce::String message;
        bool cancelled = false;

        for (auto& take : takes)
        {
            if (threadShouldExit()) { cancelled = true; break; }
            curNote.store (take.note);
            curVel.store (take.velocity);
            curBpm.store (take.bpm);
            head.bpm = take.bpm > 0 ? (double) take.bpm : bpm;

            settle();
            head.position = 0;

            const int hold = juce::jmax (1, (int) (take.holdSec * sr));
            const int maxLen = hold + (int) (settings.maxTailSec * sr) + maxLatency + block;
            const int quietNeeded = juce::jmax (block, (int) (sr * 0.12));

            std::vector<juce::AudioBuffer<float>> rec (parts.size());
            for (auto& r : rec) { r.setSize (2, maxLen); r.clear(); }

            int pos = 0, quiet = 0;
            bool offSent = false;
            while (pos < maxLen)
            {
                if (threadShouldExit()) { cancelled = true; break; }
                const int n = juce::jmin (block, maxLen - pos);
                const int offAt = (! offSent && hold >= pos && hold < pos + n) ? hold - pos : -1;
                renderBlock (n, &rec, pos, pos == 0, take.note, take.velocity, offAt);
                if (offAt >= 0) offSent = true;
                pos += n;
                head.position += n;

                float peak = 0.0f;
                for (size_t k = 0; k < parts.size(); ++k) peak = juce::jmax (peak, peakOf (rec[k], pos - n, n));
                level.store (peak);

                if (offSent && pos > hold + maxLatency)
                {
                    quiet = peak < thresh ? quiet + n : 0;
                    if (quiet >= quietNeeded) break;
                }
            }
            if (cancelled) break;
            if (! offSent)
                renderBlock (block, nullptr, 0, false, take.note, take.velocity, 0);   // the note-off, late

            // Sum the slots, each shifted by its own latency
            Rendered out;
            out.take = take;
            out.holdEnd = hold;
            out.audio.setSize (2, pos);
            out.audio.clear();
            for (size_t k = 0; k < parts.size(); ++k)
            {
                const int lat = parts[k]->latency();
                const float g = parts[k]->gain.load();
                if (lat >= pos) continue;
                for (int c = 0; c < 2; ++c)
                    out.audio.addFrom (c, 0, rec[k], c, lat, pos - lat, g);
            }
            applyChannels (out.audio, settings.channels);
            results.push_back (std::move (out));
            done.fetch_add (1);
        }

        // ---- Hand the synths back -------------------------------------------------
        for (auto* s : parts)
        {
            midi.clear();
            midi.addEvent (juce::MidiMessage::allNotesOff (channel), 0);
            auto& p = *s->plugin;
            const int ch = juce::jmax (1, p.getTotalNumInputChannels(), p.getTotalNumOutputChannels());
            juce::AudioBuffer<float> view (s->scratch.getArrayOfWritePointers(), ch, block);
            p.processBlock (view, midi);
            p.setNonRealtime (false);
            p.setPlayHead (nullptr);
            p.reset();
            s->lastHead = nullptr;
            s->sendNotesOff.store (true);
        }
        for (auto* s : parts) s->lock.exit();
        rack.setCaptureActive (false);
        level.store (0.0f);
        curNote.store (-1);

        if (cancelled || results.empty()) { finish (nullptr, "Capture cancelled."); return; }

        // ---- Trim, normalise, loop ---------------------------------------------------
        const bool barsMode = settings.durationInBars;
        int silentTakes = 0;
        float globalPeak = 0.0f;

        for (auto& r : results)
        {
            auto& a = r.audio;
            const int len = a.getNumSamples(), chans = a.getNumChannels();
            int first = 0, last = len - 1;

            auto loud = [&] (int i)
            {
                for (int c = 0; c < chans; ++c) if (std::abs (a.getSample (c, i)) > thresh) return true;
                return false;
            };
            while (last > 0 && ! loud (last)) --last;
            if (last <= 0) { ++silentTakes; a.setSize (chans, 0); continue; }

            if (settings.trimStart && ! barsMode)
            {
                while (first < last && ! loud (first)) ++first;
                first = juce::jmax (0, first - (int) (sr * 0.002));
            }

            if (barsMode) last = juce::jmax (last, juce::jmin (len - 1, r.holdEnd));   // keep every bar
            const int fade = (int) (sr * 0.01);
            const int end = juce::jmin (len, last + fade);

            juce::AudioBuffer<float> t (chans, juce::jmax (2, end - first));
            for (int c = 0; c < chans; ++c) t.copyFrom (c, 0, a, c, first, t.getNumSamples());
            const int f = juce::jmin (fade, t.getNumSamples());
            t.applyGainRamp (t.getNumSamples() - f, f, 1.0f, 0.0f);
            a = std::move (t);
            r.holdEnd -= first;
            globalPeak = juce::jmax (globalPeak, peakOf (a, 0, a.getNumSamples()));
        }

        if (silentTakes == (int) results.size())
        {
            finish (nullptr, "Every take was silent. Check that the synth makes sound in the Capture tab, "
                             "its MIDI channel, and the silence threshold.");
            return;
        }

        if (settings.normalize && globalPeak > 0.0f)
        {
            const float g = juce::Decibels::decibelsToGain (-1.0f) / globalPeak;
            for (auto& r : results) r.audio.applyGain (g);
        }

        // ---- Zones ---------------------------------------------------------------------
        auto inst = std::make_shared<Instrument>();
        inst->source = Instrument::Source::capture;
        inst->name = settings.name.trim().isNotEmpty() ? settings.name.trim() : rack.audibleNames();
        inst->tempoLoop = barsMode;
        inst->loopBpm = (float) bpm;
        inst->loopBars = (float) (settings.bars * settings.beatsPerBar() / 4.0);   // in 4/4 bars

        std::map<int, KeyZone> zoneOf;
        for (auto& kz : calculateZones (settings)) zoneOf[kz.root] = kz;

        const int rr = juce::jlimit (1, 4, settings.roundRobins);
        const bool bpmLayered = ! settings.parsedBpmLayers().empty();
        int loops = 0;
        std::set<int> sampledRoots;
        for (auto& r : results)
        {
            if (r.audio.getNumSamples() <= 2) continue;
            const auto& t = r.take;
            const auto kz = zoneOf.count (t.root) ? zoneOf[t.root] : KeyZone { t.root, t.root, t.root };
            sampledRoots.insert (t.root);

            Zone z;
            z.lokey = kz.lo;  z.hikey = kz.hi;  z.keycenter = t.root;
            z.lovel = t.lovel;  z.hivel = t.hivel;
            z.seqLength = rr;   z.seqPosition = t.rr + 1;
            z.recordedVelocity = t.velocity;
            z.bpm = t.bpm;
            z.sampleRate = sr;

            juce::String n = t.name.isNotEmpty() ? t.name
                                                 : fileSafe (inst->name) + "_" + noteName (t.note).replace ("#", "s");
            const bool manyVel = settings.layersFor (t.note).size() > 1;
            if (t.name.isEmpty() || manyVel) n << "_v" << t.velocity;
            if (rr > 1)     n << "_rr" << (t.rr + 1);
            if (bpmLayered) n << "_" << t.bpm << "bpm";
            z.sampleName = n;

            z.audio = std::move (r.audio);
            if (settings.autoLoop && ! barsMode && makeLoop (z, r.holdEnd, sr)) ++loops;
            inst->zones.push_back (std::move (z));
        }

        inst->captureInfo << rack.audibleNames() << "  |  " << (int) sampledRoots.size() << " keys";
        if (settings.velocityLayers > 1) inst->captureInfo << ", " << settings.velocityLayers << " vel";
        if (rr > 1) inst->captureInfo << ", " << rr << " rr";
        if (bpmLayered) inst->captureInfo << ", " << (int) settings.parsedBpmLayers().size() << " tempos";
        if (settings.channels != CaptureSettings::stereo) inst->captureInfo << ", mono";
        if (barsMode) inst->captureInfo << ", " << juce::String (settings.bars, 2).trimCharactersAtEnd ("0").trimCharactersAtEnd (".")
                                        << " bar" << (settings.bars != 1.0f ? "s" : "") << " " << settings.timeSigNum << "/" << settings.timeSigDen;

        message = "Captured " + juce::String ((int) inst->zones.size()) + " samples";
        if (loops > 0) message << ", " << loops << " looped";
        if (silentTakes > 0) message << " (" << silentTakes << " silent take" << (silentTakes > 1 ? "s" : "") << " skipped)";
        finish (inst, message);
    }
}
