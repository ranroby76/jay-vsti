// Jay - capture: renders every unmuted slot together, note by note, into one
// multisampled instrument. Turbo renders offline (as fast as the synths can go),
// Real-time renders at the speed of the clock (for synths that need it).
#pragma once

#include <JuceHeader.h>
#include "HostSlots.h"
#include "Instrument.h"
#include <atomic>
#include <functional>
#include <map>
#include <set>

namespace jay
{
    struct VelRange { int lo = 1, hi = 127; };

    // One key's own settings (the "E" button on the sampling keyboard)
    struct KeyOverride
    {
        bool customVel = false;
        std::vector<VelRange> layers { { 1, 127 } };
        bool customDur = false;
        bool durInBars = false;
        float durSec = 3.0f, durBars = 1.0f;
        bool customShift = false;
        int shift = 0;                       // the sample is placed this many keys away
        juce::String name;                   // replaces "<name>_<note>" in file names

        bool any() const { return customVel || customDur || customShift || name.isNotEmpty(); }
    };

    struct CaptureSettings
    {
        juce::String name { "Captured" };

        // ---- Keys (the sampling keyboard) ---------------------------------------
        std::set<int> keys;                          // the notes that are sampled
        std::map<int, KeyOverride> overrides;        // per key
        std::map<int, int> boundaries;               // dragged zone edges: 0 = first low key,
                                                     // -1 = last high key, n = low key of zone n
        // ---- Layers -------------------------------------------------------------
        int   velocityLayers = 1;                    // 1..8: how many layers every key gets
        std::vector<VelRange> velLayers { { 1, 127 } };  // their ranges (Edit next to the slider);
                                                     // a count that no longer matches = even split
        int   roundRobins = 1;                       // 1..4
        juce::String bpmLayers;                      // "80, 120, 160" - empty = one pass

        // ---- Time ---------------------------------------------------------------
        bool  durationInBars = false;
        float holdSec = 3.0f;                        // note length (time mode)
        float bars = 1.0f;                           // note length (bars mode)
        int   timeSigNum = 4, timeSigDen = 4;
        bool  useHostTempo = true;
        float bpm = 120.0f;

        // ---- Recording ----------------------------------------------------------
        enum Channels { stereo = 0, monoLeft, monoMix };
        enum Speed { realTime = 0, turbo };
        int   channels = stereo;
        int   speed = turbo;
        float maxTailSec = 4.0f;                     // release tail, at most
        float thresholdDb = -60.0f;                  // silence below this ends a take
        int   midiChannel = 1;

        // ---- Result -------------------------------------------------------------
        bool  noKeyRanges = false;                   // every sample on its own key only
        bool  fillGaps = true;                       // first / last zone reach 0 / 127
        bool  normalize = true;
        bool  trimStart = true;
        bool  autoLoop = false;
        bool  unloadAfter = false;
        bool  saveToFolder = true;                   // write a .frb to the samples folder

        CaptureSettings();
        juce::ValueTree save() const;
        void load (const juce::ValueTree&);

        std::vector<int> parsedBpmLayers() const;    // 20..300, sorted, unique
        std::vector<VelRange> globalLayers() const;  // the layers of every key without its own
        void setGlobalLayers (std::vector<VelRange>);
        bool globalLayersEven() const;
        std::vector<VelRange> layersFor (int key) const;
        double secondsFor (int key, double bpm) const;
        int  shiftFor (int key) const;
        double beatsPerBar() const                   { return timeSigNum * 4.0 / juce::jmax (1, timeSigDen); }
        void setKeys (const std::set<int>&);         // also drops stale overrides and edges
    };

    std::vector<VelRange> evenLayers (int n);       // n even layers over 1..127

    // The zone each sampled key ends up covering
    struct KeyZone { int root = 60, lo = 60, hi = 60; };
    std::vector<KeyZone> calculateZones (const CaptureSettings&);

    struct Take
    {
        int note = 60;          // played on the synth
        int root = 60;          // where the sample is placed (note + key shift)
        int velocity = 127, lovel = 1, hivel = 127;
        int rr = 0;
        float holdSec = 1.0f;
        int bpm = 0;            // BPM layer (0 = no layers)
        juce::String name;      // the key's own name, if any
    };

    std::vector<Take> buildTakes (const CaptureSettings&, double bpm, juce::String& error);
    double estimateSeconds (const CaptureSettings&, double bpm);   // audio length, upper bound

    // Where captures are saved (remembered between sessions)
    juce::File samplesFolder();
    void setSamplesFolder (const juce::File&);
    juce::File uniqueFileIn (const juce::File& folder, const juce::String& name, const juce::String& ext);

    // Capture presets: every setting of the Capture tab (keys, E settings, zone edges, Settings page)
    // in a .jaypreset file. Loading one keeps the instrument name.
    inline const char* capturePresetExt = ".jaypreset";
    juce::File capturePresetsFolder();                    // last used, or Documents/Fanan/Jay/Capture Presets
    void setCapturePresetsFolder (const juce::File&);
    bool saveCapturePreset (const CaptureSettings&, const juce::File&, juce::String& error);
    bool loadCapturePreset (CaptureSettings&, const juce::File&, juce::String& error);

    class CaptureEngine : private juce::Thread
    {
    public:
        explicit CaptureEngine (SlotRack&);
        ~CaptureEngine() override;

        // Message thread. hostBpm is used when settings.useHostTempo.
        bool start (const CaptureSettings&, double hostBpm, juce::String& error);
        void cancel();
        void cancelAndWait()     { stopThread (15000); }
        bool running() const { return isThreadRunning(); }

        int  takesDone() const   { return done.load(); }
        int  takesTotal() const  { return total.load(); }
        int  currentNote() const { return curNote.load(); }
        int  currentVelocity() const { return curVel.load(); }
        int  currentBpm() const  { return curBpm.load(); }
        float currentLevel() const { return level.load(); }

        // Message thread, when a capture ends. inst is null when cancelled or failed.
        std::function<void (std::shared_ptr<Instrument> inst, const juce::String& message)> onFinished;

    private:
        struct Player;

        SlotRack& rack;
        CaptureSettings settings;
        std::vector<Take> takes;
        std::vector<int> slotIndices;
        double bpm = 120.0;

        std::atomic<int> done { 0 }, total { 0 }, curNote { -1 }, curVel { 0 }, curBpm { 0 };
        std::atomic<float> level { 0.0f };
        std::shared_ptr<bool> alive = std::make_shared<bool> (true);

        void run() override;
        void finish (std::shared_ptr<Instrument>, const juce::String&);
    };
}
